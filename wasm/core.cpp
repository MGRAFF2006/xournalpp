#include "core.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <cairo.h>
#include <zip.h>
#include <zlib.h>

#include "control/Control.h"
#include "control/PdfCache.h"
#include "control/ToolHandler.h"
#include "control/settings/Settings.h"
#include "control/shaperecognizer/ShapeRecognizer.h"
#include "control/tools/EraseHandler.h"
#include "control/tools/Selector.h"
#include "control/tools/TextSession.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "gui/LegacyRedrawable.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/Layer.h"
#include "model/PageListener.h"
#include "model/Stroke.h"
#include "model/Text.h"
#include "model/XojPage.h"
#include "pdf/base/XojCairoPdfExport.h"
#include "undo/ColorUndoAction.h"
#include "undo/DeleteUndoAction.h"
#include "undo/GroupUndoAction.h"
#include "undo/InsertUndoAction.h"
#include "undo/MoveUndoAction.h"
#include "undo/RotateUndoAction.h"
#include "undo/ScaleUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "util/PathUtil.h"
#include "util/Range.h"
#include "view/GeometryToolFace.h"
#include "view/DocumentView.h"
#include "view/View.h"

#include "config.h"

namespace {
using xoj::util::Rectangle;

/// Collects the areas of one page that have to be drawn again
class Changes final: public PageListener {
public:
    Changes(int index, const PageRef& page): index(index), page(page) { registerToHandler(page); }
    ~Changes() override { unregisterFromHandler(); }

    void rectChanged(Rectangle<double>& r) override { add(Range(r)); }
    void rangeChanged(Range& r) override { add(r); }
    void elementChanged(const Element* e) override { add(Range(e->getBoundingBox())); }
    void elementsChanged(const std::vector<const Element*>& elements, const Range& r) override {
        add(r);
        for (const Element* e: elements) {
            elementChanged(e);
        }
    }
    void pageChanged() override { add(Range(0, 0, page->getWidth(), page->getHeight())); }

    void add(const Range& r) { area = area ? area->unite(r) : r; }

    int index;
    const int id = ++lastId;
    PageRef page;
    std::optional<Range> area;

private:
    static inline int lastId = 0;
};

/// The page view of the eraser
class EraserView final: public LegacyRedrawable {
public:
    explicit EraserView(Changes& changes): changes(changes) {}
    void repaintArea(double, double, double, double) const override {}
    void repaintPage() const override {}
    void rerenderPage(bool) override { changes.pageChanged(); }
    void rerenderRect(double x, double y, double w, double h) override { changes.add(Range(x, y, x + w, y + h)); }
    GdkRGBA getSelectionColor() override { return {}; }
    void deleteViewBuffer() override {}

private:
    Changes& changes;
};

struct Session {
    explicit Session(std::unique_ptr<Document> d): doc(std::move(d)), control(doc.get()), undo(&control) {
        resetPdf();
        followPages();
    }
    /// To be called whenever pages were added, removed or moved
    void followPages() {
        auto before = std::move(changes);
        changes.clear();
        for (size_t i = 0; i < doc->getPageCount(); ++i) {
            const auto page = doc->getPage(i);
            auto it = std::find_if(before.begin(), before.end(), [&](const auto& c) { return c && c->page == page; });
            changes.push_back(it != before.end() ? std::move(*it) :
                                                   std::make_unique<Changes>(static_cast<int>(i), page));
            changes.back()->index = static_cast<int>(i);
        }
        ++pagesVersion;
    }
    void resetPdf() { pdf = std::make_unique<PdfCache>(doc->getPdfDocument(), &settings); }

    std::unique_ptr<Document> doc;
    Control control;
    std::vector<std::unique_ptr<Changes>> changes;  ///< by page
    int pagesVersion = 0;
    UndoRedoHandler undo;
    Settings settings;
    std::unique_ptr<PdfCache> pdf;
    ToolHandler eraser;
    std::unique_ptr<EraserView> eraserView;
    std::unique_ptr<EraseHandler> erase;
    int erasePage = -1;

    // The selection. Its elements stay in their layer, except while they are lifted.
    int selectedPage = -1;
    Layer* selectedLayer = nullptr;
    std::vector<Element*> selected;
    InsertionOrder lifted;

    std::unique_ptr<TextSession> text;
    int textPage = -1;
    int linesOf = -1;                ///< The cursor when core_text_lines was asked
    std::array<int, 2> lines{-1, -1};  ///< and what it answered
    Range textArea;  ///< as drawn last
};

std::unique_ptr<Session> session;
constexpr Color SELECTION_COLOR(0xffb8ccf5U);
std::string error;
std::string missingPdf;
unsigned int threads = 1;
bool recognized = false;

DocumentHandler& documentHandler() {
    static DocumentHandler handler;
    return handler;
}

/// Another order of pages, with some more or less
class PagesUndoAction final: public UndoAction {
public:
    PagesUndoAction(std::vector<PageRef> before, std::vector<PageRef> after):
            UndoAction("PagesUndoAction"), before(std::move(before)), after(std::move(after)) {}
    bool undo(Control*) override { return apply(before); }
    bool redo(Control*) override { return apply(after); }
    std::string getText() override { return "Pages"; }
    std::vector<PageRef> getPages() override { return {}; }

private:
    static bool apply(const std::vector<PageRef>& pages) {
        auto& doc = *session->doc;
        doc.lock();
        while (doc.getPageCount() > 0) {
            doc.deletePage(doc.getPageCount() - 1);
        }
        doc.addPages(pages.begin(), pages.end());
        doc.unlock();
        session->followPages();
        return true;
    }
    std::vector<PageRef> before;
    std::vector<PageRef> after;
};

/// Lets `change` rearrange the pages, so that it can be undone
template <typename Change>
void changePages(Change&& change) {
    std::vector<PageRef> before;
    for (size_t i = 0; i < session->doc->getPageCount(); ++i) {
        before.push_back(session->doc->getPage(i));
    }
    auto after = before;
    change(after);
    auto action = std::make_unique<PagesUndoAction>(std::move(before), std::move(after));
    action->redo(nullptr);
    session->undo.addUndoAction(std::move(action));
}

PageRef pageAt(int page) {
    if (!session || page < 0 || static_cast<size_t>(page) >= session->doc->getPageCount()) {
        return nullptr;
    }
    return session->doc->getPage(static_cast<size_t>(page));
}

/// Everything that was drawn is opaque or meant to be blended by the browser, which wants RGBA and no premultiplied alpha
void toRgba(uint8_t* rgba, size_t pixels, bool opaque) {
    auto* pixel = reinterpret_cast<uint32_t*>(rgba);
    for (size_t i = 0; i < pixels; ++i) {
        const uint32_t v = pixel[i];
        const uint32_t a = v >> 24;
        if (opaque || a == 0 || a == 255) {
            pixel[i] = (v & 0xff00ff00U) | (v & 0xffU) << 16 | (v >> 16 & 0xffU);
        } else {
            auto plain = [a](uint32_t c) { return std::min(255U, (c * 255 + a / 2) / a); };
            pixel[i] = a << 24 | plain(v & 0xffU) << 16 | plain(v >> 8 & 0xffU) << 8 | plain(v >> 16 & 0xffU);
        }
    }
}

template <typename Draw>
int renderTo(uint8_t* rgba, int width, int height, double pixelsPerUnit, double x, double y, bool opaque, Draw&& draw) {
    if (width <= 0 || height <= 0 || !rgba) {
        return 1;
    }
    const auto pixels = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::memset(rgba, 0, pixels * 4);
    cairo_surface_t* surface = cairo_image_surface_create_for_data(rgba, CAIRO_FORMAT_ARGB32, width, height, 4 * width);
    cairo_t* cr = cairo_create(surface);
    cairo_translate(cr, -x, -y);
    cairo_scale(cr, pixelsPerUnit, pixelsPerUnit);
    draw(cr);
    const auto status = cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
    toRgba(rgba, pixels, opaque);
    return status == CAIRO_STATUS_SUCCESS ? 0 : 1;
}

void putBack() {
    if (!session || session->lifted.empty()) {
        return;
    }
    for (auto& [element, pos]: session->lifted) {
        session->selectedLayer->insertElement(std::move(element), pos);
    }
    session->lifted.clear();
}

Range selectionRange() {
    Range r;
    for (const Element* e: session->selected) {
        r = r.unite(Range(e->getBoundingBox()));
    }
    return r;
}

void changed(const Range& r) {
    if (session->selectedPage >= 0 && !r.empty()) {
        Range copy = r;
        pageAt(session->selectedPage)->fireRangeChanged(copy);
    }
}

int startSelection(int page, Layer* layer, std::vector<Element*> elements) {
    session->selectedPage = elements.empty() ? -1 : page;
    session->selectedLayer = elements.empty() ? nullptr : layer;
    session->selected = std::move(elements);
    return static_cast<int>(session->selected.size());
}

/// Every change of the document starts here: nothing may be in the air
bool ready(int page = -1) {
    if (!session) {
        return false;
    }
    putBack();
    if (page != session->erasePage) {
        core_erase_end();
    }
    core_text_end();
    return true;
}

/// The page has to be drawn again where the text was and where it is now
void textChanged() {
    auto& changes = *session->changes[static_cast<size_t>(session->textPage)];
    changes.add(session->textArea);
    session->textArea = session->text->getBounds();
    changes.add(session->textArea);
}

/// Has the edited text in the document while it lives
class TextInPlace {
public:
    TextInPlace() {
        if (!session || !session->text || session->text->getContent().empty()) {
            return;
        }
        session->text->updateContent();
        auto copy = session->text->getText().cloneText();
        shown = copy.get();
        layer = pageAt(session->textPage)->getSelectedLayer();
        if (const auto* original = session->text->getOriginal()) {
            hidden = layer->removeElement(original);
        }
        if (hidden.e) {
            layer->insertElement(std::move(copy), hidden.pos);
        } else {
            layer->addElement(std::move(copy));
        }
    }
    ~TextInPlace() {
        if (shown) {
            layer->removeElement(shown);
        }
        if (hidden.e) {
            layer->insertElement(std::move(hidden.e), hidden.pos);
        }
    }
    TextInPlace(const TextInPlace&) = delete;
    TextInPlace& operator=(const TextInPlace&) = delete;

private:
    Layer* layer = nullptr;
    const Element* shown = nullptr;
    InsertionPosition hidden;
};

bool addFile(zip_t* zip, const std::string& name, zip_source_t* source, bool compress) {
    const auto index = source ? zip_file_add(zip, name.c_str(), source, ZIP_FL_ENC_UTF_8) : -1;
    if (index < 0) {
        if (source) {
            zip_source_free(source);
        }
        error = zip_strerror(zip);
        return false;
    }
    return zip_set_file_compression(zip, static_cast<zip_uint64_t>(index), compress ? ZIP_CM_DEFLATE : ZIP_CM_STORE, 0) == 0;
}
}  // namespace

int core_open(const char* path) {
    session.reset();
    error.clear();
    missingPdf.clear();
    try {
        const fs::path file(path);
        std::unique_ptr<Document> doc;
        if (Util::hasPdfFileExt(file)) {
            doc = std::make_unique<Document>(&documentHandler());
            if (!doc->readPdf(file, /*initPages=*/true, /*attachToDocument=*/true)) {
                error = doc->getLastErrorMsg();
                return -1;
            }
        } else {
            LoadHandler loader;
            // The loader's document belongs to the loader, so the pages move to one that stays
            const auto loaded = loader.loadDocument(file);
            doc = std::make_unique<Document>(&documentHandler());
            doc->lock();  // assigning expects it
            *doc = *loaded;
            doc->unlock();
            missingPdf = loader.isAttachedPdfMissing() ? file.filename().string() + ".bg.pdf" :
                                                         loader.getMissingPdfFilename().string();
        }
        if (doc->getPdfPageCount() > 0 && !doc->isAttachPdf()) {
            // A browser has no other files, so the note keeps its PDF
            doc->readPdf(doc->getPdfFilepath(), false, true);
        }
        session = std::make_unique<Session>(std::move(doc));
        return static_cast<int>(session->doc->getPageCount());
    } catch (const std::exception& e) {
        error = e.what();
        return -1;
    }
}

const char* core_error() { return error.c_str(); }
const char* core_missing_pdf() { return missingPdf.c_str(); }

int core_set_pdf(const char* path) {
    if (!ready() || !session->doc->readPdf(path, false, true)) {
        error = session ? session->doc->getLastErrorMsg() : "No document is open.";
        return 1;
    }
    missingPdf.clear();
    session->resetPdf();
    for (auto& c: session->changes) {
        c->pageChanged();
    }
    return 0;
}

int core_page_count() { return session ? static_cast<int>(session->doc->getPageCount()) : 0; }

int core_page_id(int page) { return pageAt(page) ? session->changes[static_cast<size_t>(page)]->id : 0; }

int core_pages_version() { return session ? session->pagesVersion : 0; }

int core_page_add(int at) {
    if (!session || at < 0 || at > core_page_count() || !ready()) {
        return 1;
    }
    core_select_none();
    const auto model = pageAt(std::max(0, at - 1));
    auto page = std::make_shared<XojPage>(model->getWidth(), model->getHeight());
    const auto type = model->getBackgroundType();
    page->setBackgroundType(type.isSpecial() ? PageType(PageTypeFormat::Plain) : type);
    page->setBackgroundColor(type.isSpecial() ? Colors::white : model->getBackgroundColor());
    changePages([&](auto& pages) { pages.insert(pages.begin() + at, page); });
    return 0;
}

int core_page_duplicate(int page) {
    const auto p = pageAt(page);
    if (!p || !ready()) {
        return 1;
    }
    core_select_none();
    changePages([&](auto& pages) { pages.insert(pages.begin() + page + 1, std::make_shared<XojPage>(*p)); });
    return 0;
}

int core_page_delete(int page) {
    if (!pageAt(page) || core_page_count() < 2 || !ready()) {
        return 1;
    }
    core_select_none();
    changePages([&](auto& pages) { pages.erase(pages.begin() + page); });
    return 0;
}

int core_page_move(int page, int to) {
    const auto p = pageAt(page);
    if (!p || !pageAt(to) || !ready()) {
        return 1;
    }
    if (page != to) {
        core_select_none();
        changePages([&](auto& pages) {
            pages.erase(pages.begin() + page);
            pages.insert(pages.begin() + to, p);
        });
    }
    return 0;
}

double core_page_width(int page) {
    auto p = pageAt(page);
    return p ? p->getWidth() : 0;
}

double core_page_height(int page) {
    auto p = pageAt(page);
    return p ? p->getHeight() : 0;
}

int core_page_elements(int page) {
    auto p = pageAt(page);
    int count = 0;
    if (p) {
        for (const Layer* l: p->getLayersView()) {
            count += static_cast<int>(l->getElementsView().size());
        }
    }
    return count;
}

void core_set_threads(int count) { threads = static_cast<unsigned int>(std::clamp(count, 1, 16)); }

int core_render(int page, double pixelsPerUnit, int x, int y, int width, int height, uint8_t* rgba) {
    auto p = pageAt(page);
    if (!p) {
        return 1;
    }
    return renderTo(rgba, width, height, pixelsPerUnit, x, y, true, [&](cairo_t* cr) {
        DocumentView view;
        view.setPdfCache(session->pdf.get());
        view.setThreadCount(threads);
        view.drawPage(p, cr, false);
        if (session->text && session->textPage == page) {
            cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);  // as TextView, so that nothing changes at the end
            session->text->draw(cr);
        }
    });
}

int core_take_change(int* page, double* area) {
    if (!session) {
        return 0;
    }
    for (auto& c: session->changes) {
        // Text that follows the page or flows around drawings may have moved
        if (c->area && c->page->hasPageLayoutText() && c->page->refreshTextLayout()) {
            c->pageChanged();
        }
        if (c->area && session->text && session->textPage == c->index && session->text->pageChanged()) {
            textChanged();
        }
        if (c->area && !c->area->empty()) {
            *page = c->index;
            area[0] = c->area->minX;
            area[1] = c->area->minY;
            area[2] = c->area->getWidth();
            area[3] = c->area->getHeight();
            c->area.reset();
            return 1;
        }
        c->area.reset();
    }
    return 0;
}

int core_add_stroke(int page, const double* points, int count, uint32_t rgb, double width, int tool, int recognize) {
    auto p = pageAt(page);
    recognized = false;
    if (!p || count < 2 || !ready()) {
        return 1;
    }
    auto stroke = std::make_unique<Stroke>();
    stroke->setToolType(tool == CORE_HIGHLIGHTER ? StrokeTool::HIGHLIGHTER : StrokeTool::PEN);
    stroke->setWidth(width);
    stroke->setColor(Color(rgb));
    for (int i = 0; i < count; ++i) {
        const double w = points[3 * i + 2];
        stroke->addPoint(Point(points[3 * i], points[3 * i + 1], w > 0 ? w : Point::NO_PRESSURE));
    }
    if (recognize) {
        ShapeRecognizer recognizer;
        if (auto shape = recognizer.recognizePatterns(stroke.get(), 30)) {
            stroke = std::move(shape);
            recognized = true;
        }
    }
    Layer* layer = p->getSelectedLayer();
    const Element* element = stroke.get();
    layer->addElement(std::move(stroke));
    session->undo.addUndoAction(std::make_unique<InsertUndoAction>(p, layer, element));
    p->fireElementChanged(element);
    return 0;
}

int core_recognized() { return recognized; }

void core_erase(int page, double x, double y, double halfSize, int wholeStrokes) {
    auto p = pageAt(page);
    if (!p || !ready(page)) {
        return;
    }
    if (!session->erase) {
        core_select_none();
        session->eraser.halfEraserSize = halfSize;
        session->eraser.eraserType = wholeStrokes ? ERASER_TYPE_DELETE_STROKE : ERASER_TYPE_DEFAULT;
        session->eraserView = std::make_unique<EraserView>(*session->changes[static_cast<size_t>(page)]);
        session->erase = std::make_unique<EraseHandler>(&session->undo, session->doc.get(), p, &session->eraser,
                                                        session->eraserView.get());
        session->erasePage = page;
    }
    session->erase->erase(x, y);
}

void core_erase_end() {
    if (session && session->erase) {
        // Finishing replaces the touched strokes by their parts, which look the same as before
        auto& changes = *session->changes[static_cast<size_t>(session->erasePage)];
        auto area = changes.area;
        session->erase->finalize();
        changes.area = area;
        session->erase.reset();
        session->eraserView.reset();
        session->erasePage = -1;
    }
}

int core_can_undo() { return session && session->undo.canUndo(); }
int core_can_redo() { return session && session->undo.canRedo(); }

int core_undo() {
    if (!ready() || !session->undo.canUndo()) {
        return 1;
    }
    core_select_none();
    session->undo.undo();
    return 0;
}

int core_redo() {
    if (!ready() || !session->undo.canRedo()) {
        return 1;
    }
    core_select_none();
    session->undo.redo();
    return 0;
}

int core_select(int page, const double* outline, int count, int box) {
    auto p = pageAt(page);
    if (!p || count < 2 || !ready()) {
        return 0;
    }
    std::unique_ptr<Selector> selector;
    if (box) {
        selector = std::make_unique<RectangularSelector>(outline[0], outline[1], true);
    } else {
        selector = std::make_unique<LassoSelector>(outline[0], outline[1], true);
    }
    for (int i = 1; i < count; ++i) {
        selector->currentPos(outline[2 * i], outline[2 * i + 1]);
    }
    const size_t layerId = selector->finalize(p, false, session->doc.get());
    if (layerId == 0) {
        return startSelection(page, nullptr, {});
    }
    std::vector<Element*> elements;
    for (const auto& ref: selector->releaseElements()) {
        elements.push_back(const_cast<Element*>(ref.e));
    }
    p->setSelectedLayerId(layerId);
    return startSelection(page, p->getSelectedLayer(), std::move(elements));
}

int core_select_at(int page, double x, double y, double reach) {
    auto p = pageAt(page);
    if (!p || !ready()) {
        return 0;
    }
    const auto active = p->getSelectedLayerId();
    for (size_t id = p->getLayerCount(); id > 0; --id) {
        p->setSelectedLayerId(id);
        Layer* layer = p->getSelectedLayer();
        if (!layer->isVisible()) {
            continue;
        }
        auto& elements = layer->getElements();
        for (auto it = elements.rbegin(); it != elements.rend(); ++it) {
            Element* e = it->get();
            const auto* stroke = dynamic_cast<const Stroke*>(e);
            const bool hit = stroke ? stroke->intersects(x, y, reach) : e->intersectsArea(x - 1, y - 1, 2, 2);
            if (hit) {
                return startSelection(page, layer, {e});
            }
        }
    }
    p->setSelectedLayerId(active);
    return startSelection(page, nullptr, {});
}

int core_select_all(int page) {
    auto p = pageAt(page);
    if (!p || !ready()) {
        return 0;
    }
    Layer* layer = p->getSelectedLayer();
    std::vector<Element*> all;
    for (auto& e: layer->getElements()) {
        all.push_back(e.get());
    }
    return startSelection(page, layer, std::move(all));
}

void core_select_none() {
    if (session) {
        putBack();
        startSelection(-1, nullptr, {});
    }
}

int core_selected() { return session ? static_cast<int>(session->selected.size()) : 0; }

int core_selection_area(double* area) {
    if (!core_selected()) {
        return 0;
    }
    const Range r = selectionRange();
    area[0] = r.minX;
    area[1] = r.minY;
    area[2] = r.getWidth();
    area[3] = r.getHeight();
    return 1;
}

int core_selection_only_ink() {
    return core_selected() && std::all_of(session->selected.begin(), session->selected.end(),
                                          [](const Element* e) { return e->getType() == ELEMENT_STROKE; });
}

void core_selection_lift() {
    if (!core_selected() || !session->lifted.empty()) {
        return;
    }
    InsertionOrderRef refs;
    for (Element* e: session->selected) {
        refs.emplace_back(e, session->selectedLayer->indexOf(e));
    }
    std::sort(refs.begin(), refs.end());
    session->lifted = session->selectedLayer->removeElementsAt(refs);
    changed(selectionRange());
}

int core_render_selection(double pixelsPerUnit, double x, double y, int width, int height, uint8_t* rgba) {
    if (!core_selected()) {
        return 1;
    }
    return renderTo(rgba, width, height, pixelsPerUnit, x, y, false, [&](cairo_t* cr) {
        const auto context = xoj::view::Context::createDefault(cr);
        for (const Element* e: session->selected) {
            xoj::view::ElementView::createFromElement(e)->draw(context);
        }
    });
}

int core_render_guide(int compass, double size, double pixelsPerUnit, double x, double y, int width, int height, uint8_t* rgba) {
    return renderTo(rgba, width, height, pixelsPerUnit, x, y, false, [&](cairo_t* cr) {
        if (compass) {
            xoj::view::CompassFace(size).draw(cr);
        } else {
            xoj::view::SetsquareFace(size).draw(cr);
        }
    });
}

void core_selection_drop(double fx, double fy, double dx, double dy, double angle) {
    if (!core_selected()) {
        return;
    }
    putBack();
    const PageRef page = pageAt(session->selectedPage);
    auto& elements = session->selected;
    Range area = selectionRange();
    auto same = [](double a, double b) { return std::abs(a - b) < 1e-9; };
    auto group = std::make_unique<GroupUndoAction>();
    bool any = false;
    if (!same(fx, 1) || !same(fy, 1)) {
        // The place that stays where it is. Without one in a direction, that direction is only moved.
        const double x0 = same(fx, 1) ? 0 : dx / (1 - fx);
        const double y0 = same(fy, 1) ? 0 : dy / (1 - fy);
        for (Element* e: elements) {
            e->scale(x0, y0, fx, fy, 0, false);
        }
        group->addAction(std::make_unique<ScaleUndoAction>(page, &elements, x0, y0, fx, fy, 0, false));
        dx = same(fx, 1) ? dx : 0;
        dy = same(fy, 1) ? dy : 0;
        any = true;
    }
    if (!same(dx, 0) || !same(dy, 0)) {
        for (Element* e: elements) {
            e->move(dx, dy);
        }
        group->addAction(std::make_unique<MoveUndoAction>(session->selectedLayer, page, elements, dx, dy,
                                                          session->selectedLayer, page));
        any = true;
    }
    if (!same(angle, 0)) {
        const Range now = selectionRange();
        const double x0 = (now.minX + now.maxX) / 2;
        const double y0 = (now.minY + now.maxY) / 2;
        for (Element* e: elements) {
            e->rotate(x0, y0, angle);
        }
        group->addAction(std::make_unique<RotateUndoAction>(page, &elements, x0, y0, angle));
        any = true;
    }
    if (any) {
        session->undo.addUndoAction(std::move(group));
    }
    changed(area.unite(selectionRange()));
}

void core_selection_delete() {
    if (!core_selected()) {
        return;
    }
    putBack();
    const Range area = selectionRange();
    auto undo = std::make_unique<DeleteUndoAction>(pageAt(session->selectedPage), false);
    for (Element* e: session->selected) {
        auto [element, pos] = session->selectedLayer->removeElement(e);
        undo->addElement(session->selectedLayer, std::move(element), pos);
    }
    session->undo.addUndoAction(std::move(undo));
    changed(area);
    startSelection(-1, nullptr, {});
}

void core_selection_duplicate(double dx, double dy) {
    if (!core_selected()) {
        return;
    }
    putBack();
    std::vector<Element*> copies;
    std::vector<const Element*> added;
    for (const Element* e: session->selected) {
        auto copy = e->clone();
        copy->move(dx, dy);
        copies.push_back(copy.get());
        added.push_back(copy.get());
        session->selectedLayer->addElement(std::move(copy));
    }
    session->undo.addUndoAction(
            std::make_unique<InsertsUndoAction>(pageAt(session->selectedPage), session->selectedLayer, added));
    session->selected = std::move(copies);
    changed(selectionRange());
}

void core_selection_color(uint32_t rgb) {
    if (!core_selected()) {
        return;
    }
    putBack();
    auto undo = std::make_unique<ColorUndoAction>(pageAt(session->selectedPage), session->selectedLayer);
    bool any = false;
    for (Element* e: session->selected) {
        const auto type = e->getType();
        if (type == ELEMENT_STROKE || type == ELEMENT_TEXT) {
            undo->addStroke(e, e->getColor(), Color(rgb));
            e->setColor(Color(rgb));
            any = true;
        }
    }
    if (any) {
        session->undo.addUndoAction(std::move(undo));
        changed(selectionRange());
    }
}

int core_text_begin(int page, double x, double y, uint32_t rgb, const char* font, double size) {
    auto p = pageAt(page);
    if (!p || !ready()) {
        return 0;
    }
    core_select_none();
    Text* original = TextSession::findText(p, x, y);
    if (original) {
        session->text = std::make_unique<TextSession>(p, original, SELECTION_COLOR);
        p->fireElementChanged(original);
    } else {
        auto text = std::make_unique<Text>();
        text->setColor(Color(rgb));
        text->setFont(XojFont(font, size));
        text->setTransformation(xoj::util::Matrix::TRANSLATION(x, y - text->getBoundingBox().height / 2));
        text->setFollowPage(true);
        session->text = std::make_unique<TextSession>(p, std::move(text), SELECTION_COLOR);
    }
    session->textPage = page;
    session->textArea = session->text->getBounds();
    textChanged();
    return original ? 1 : 2;
}

int core_text_page() { return session && session->text ? session->textPage : -1; }

const char* core_text_content() { return core_text_page() < 0 ? "" : session->text->getContent().c_str(); }

void core_text_set(const char* content, int cursor, int anchor) {
    if (core_text_page() >= 0) {
        session->text->setContent(content);
        session->linesOf = -1;
        core_text_cursor(cursor, anchor);
        textChanged();
    }
}

void core_text_cursor(int cursor, int anchor) {
    if (core_text_page() >= 0) {
        session->text->setCursor(cursor, anchor);
        textChanged();
    }
}

int core_text_find(double x, double y) { return core_text_page() < 0 ? 0 : session->text->findPlace(x, y); }

void core_text_lines(int* places) {
    if (core_text_page() < 0) {
        places[0] = places[1] = -1;
        return;
    }
    auto& text = *session->text;
    const int cursor = text.getCursor();
    if (cursor != session->linesOf) {
        if (session->linesOf >= 0 && cursor == session->lines[0]) {
            text.moveLines(-1);
        } else if (session->linesOf >= 0 && cursor == session->lines[1]) {
            text.moveLines(1);
        } else {
            text.rememberLine();
        }
        for (const int count: {-1, 1}) {
            const auto place = text.moveLines(count);
            session->lines[count < 0 ? 0 : 1] = place.value_or(-1);
            if (place) {
                text.moveLines(-count);
            }
        }
        session->linesOf = cursor;
    }
    std::copy(session->lines.begin(), session->lines.end(), places);
}

void core_text_areas(double* areas) {
    if (core_text_page() < 0) {
        return;
    }
    const auto cursor =
            session->text->getText().getTransformation() * Rectangle<double>(session->text->getCursorBox(false));
    const Rectangle<double> frame(session->text->getBounds());
    const double values[] = {frame.x, frame.y, frame.width, frame.height, cursor.x, cursor.y, cursor.width, cursor.height};
    std::copy(std::begin(values), std::end(values), areas);
}

uint32_t core_text_color() {
    return core_text_page() < 0 ? 0 : uint32_t(session->text->getText().getColor()) & 0xffffffU;
}
double core_text_size() { return core_text_page() < 0 ? 0 : session->text->getText().getFontSize(); }
int core_text_flow() {
    return core_text_page() < 0 ? 0 :
                                  (session->text->getText().getFollowPage() ? 1 : 0) |
                                          (session->text->getText().getFlowAroundDrawings() ? 2 : 0);
}

void core_text_style(uint32_t rgb, double size, int flow) {
    if (core_text_page() < 0) {
        return;
    }
    Text& text = session->text->getText();
    text.setColor(Color(rgb));
    text.setFont(XojFont(text.getFontName(), size));
    text.setFollowPage(flow & 1);
    session->linesOf = -1;
    text.setFlowAroundDrawings(flow & 2);
    session->text->styleChanged();
    textChanged();
}

void core_text_end() {
    if (core_text_page() < 0) {
        return;
    }
    textChanged();
    // Finishing tells the listeners, which must not find a session any more
    auto text = std::move(session->text);
    session->textPage = -1;
    session->linesOf = -1;
    if (auto undo = text->finish(*session->doc)) {
        session->undo.addUndoAction(std::move(undo));
    }
}

int core_save(const char* path) {
    if (!session) {
        return 1;
    }
    putBack();
    core_erase_end();
    // Saved in the middle of typing, as it is now
    const TextInPlace text;
    error.clear();
    // The PDF behind the pages goes next to it
    const fs::path before = session->doc->getFilepath();
    session->doc->setFilepath(path);
    SaveHandler save;
    save.prepareSave(session->doc.get(), path);
    save.saveTo(path);
    session->doc->setFilepath(before);
    error = save.getErrorMessage();
    return error.empty() ? 0 : 1;
}

int core_export_pdf(const char* path) {
    if (!session) {
        return 1;
    }
    putBack();
    core_erase_end();
    const TextInPlace text;
    XojCairoPdfExport pdf(session->doc.get(), nullptr);
    if (!pdf.createPdf(path, false)) {
        error = pdf.getLastError();
        return 1;
    }
    return 0;
}

int core_save_copy(const char* path) {
    const fs::path target(path);
    if (core_save(path)) {
        return 1;
    }
    const std::string prefix = target.filename().string() + ".";
    std::vector<fs::path> attachments;
    for (const auto& entry: fs::directory_iterator(target.has_parent_path() ? target.parent_path() : fs::path("."))) {
        if (entry.path().filename().string().starts_with(prefix)) {
            attachments.push_back(entry.path());
        }
    }
    if (attachments.empty()) {
        return 0;
    }

    const fs::path plain = target.string() + "~";
    std::string xml;
    gzFile in = gzopen(path, "rb");
    std::array<char, 65536> buffer{};
    for (int n = 0; in && (n = gzread(in, buffer.data(), static_cast<unsigned int>(buffer.size()))) > 0;) {
        xml.append(buffer.data(), static_cast<size_t>(n));
    }
    const bool complete = in && gzeof(in);
    if (in) {
        gzclose(in);
    }
    int code = 0;
    zip_t* zip = complete && !xml.empty() ? zip_open(plain.c_str(), ZIP_CREATE | ZIP_TRUNCATE, &code) : nullptr;
    if (!zip) {
        error = "The copy could not be packed.";
        return 1;
    }
    // Released versions reject the type if it is written without a line break
    static const std::string mimetype = "application/xournal++\n";
    const bool newer = xml.substr(0, 400).find("fileversion=\"5\"") != std::string::npos;
    const std::string version = std::string("current=") + (newer ? "5" : "4") + "\nmin=" + (newer ? "5" : "4") + "\n";
    // The type comes first and uncompressed, so that other programs can recognize the file
    bool ok = addFile(zip, "mimetype", zip_source_buffer(zip, mimetype.data(), mimetype.size(), 0), false) &&
              addFile(zip, "META-INF/version", zip_source_buffer(zip, version.data(), version.size(), 0), true) &&
              addFile(zip, "content.xml", zip_source_buffer(zip, xml.data(), xml.size(), 0), true);
    for (const auto& file: attachments) {
        const std::string name = file.filename().string().substr(prefix.size());
        ok = ok && addFile(zip, name, zip_source_file(zip, file.c_str(), 0, ZIP_LENGTH_TO_END), false);
    }
    if (!ok) {
        zip_discard(zip);
        return 1;
    }
    if (zip_close(zip)) {
        error = zip_strerror(zip);
        zip_discard(zip);
        return 1;
    }
    std::error_code failed;
    fs::rename(plain, target, failed);
    for (const auto& file: attachments) {
        fs::remove(file);
    }
    if (failed) {
        error = failed.message();
        return 1;
    }
    return 0;
}
