#include "core.h"

#include <cstring>
#include <exception>
#include <memory>
#include <string>

#include <cairo.h>

#include "control/Control.h"
#include "control/PdfCache.h"
#include "control/ToolHandler.h"
#include "control/settings/Settings.h"
#include "control/shaperecognizer/ShapeRecognizer.h"
#include "control/tools/EraseHandler.h"
#include "control/xojfile/LoadHandler.h"
#include "control/xojfile/SaveHandler.h"
#include "gui/LegacyRedrawable.h"
#include "model/Document.h"
#include "model/Layer.h"
#include "model/Stroke.h"
#include "model/XojPage.h"
#include "undo/InsertUndoAction.h"
#include "undo/UndoRedoHandler.h"
#include "view/DocumentView.h"

namespace {
/// The page view of the eraser. The caller redraws what it shows, so nothing needs to happen here.
class NoView final: public LegacyRedrawable {
public:
    void repaintArea(double, double, double, double) const override {}
    void repaintPage() const override {}
    void rerenderPage(bool) override {}
    void rerenderRect(double, double, double, double) override {}
    GdkRGBA getSelectionColor() override { return {}; }
    void deleteViewBuffer() override {}
};

struct Session {
    explicit Session(std::unique_ptr<Document> d):
            doc(std::move(d)), control(doc.get()), undo(&control), pdf(doc->getPdfDocument(), &settings) {}

    std::unique_ptr<Document> doc;
    Control control;
    UndoRedoHandler undo;
    Settings settings;
    PdfCache pdf;
    ToolHandler eraser;
    NoView view;
    std::unique_ptr<EraseHandler> erase;
    int erasePage = -1;
};

std::unique_ptr<Session> session;
std::string error;

PageRef pageAt(int page) {
    if (!session || page < 0 || static_cast<size_t>(page) >= session->doc->getPageCount()) {
        return nullptr;
    }
    return session->doc->getPage(static_cast<size_t>(page));
}
}  // namespace

int core_open(const char* path) {
    session.reset();
    error.clear();
    try {
        session = std::make_unique<Session>(LoadHandler().loadDocument(path));
        return static_cast<int>(session->doc->getPageCount());
    } catch (const std::exception& e) {
        error = e.what();
        return -1;
    }
}

const char* core_error() { return error.c_str(); }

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

int core_render(int page, double pixelsPerUnit, int x, int y, int width, int height, uint8_t* rgba) {
    auto p = pageAt(page);
    if (!p || width <= 0 || height <= 0 || !rgba) {
        return 1;
    }
    cairo_surface_t* surface = cairo_image_surface_create_for_data(rgba, CAIRO_FORMAT_ARGB32, width, height, 4 * width);
    std::memset(rgba, 0, static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    cairo_surface_mark_dirty(surface);
    cairo_t* cr = cairo_create(surface);
    cairo_translate(cr, -x, -y);
    cairo_scale(cr, pixelsPerUnit, pixelsPerUnit);
    DocumentView view;
    view.setPdfCache(&session->pdf);
    view.drawPage(p, cr, false);
    const auto status = cairo_status(cr);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    cairo_surface_destroy(surface);
    // Pages are opaque, so premultiplication does not matter: only swap BGRA to RGBA.
    auto* pixel = reinterpret_cast<uint32_t*>(rgba);
    for (size_t i = 0, n = static_cast<size_t>(width) * static_cast<size_t>(height); i < n; ++i) {
        const uint32_t v = pixel[i];
        pixel[i] = (v & 0xff00ff00U) | (v & 0xffU) << 16 | (v >> 16 & 0xffU);
    }
    return status == CAIRO_STATUS_SUCCESS ? 0 : 1;
}

int core_add_stroke(int page, const double* points, int count, uint32_t rgb, double width, int recognize) {
    auto p = pageAt(page);
    if (!p || count < 2) {
        return 1;
    }
    auto stroke = std::make_unique<Stroke>();
    stroke->setWidth(width);
    stroke->setColor(Color(rgb));
    for (int i = 0; i < count; ++i) {
        stroke->addPoint(Point(points[3 * i], points[3 * i + 1], points[3 * i + 2]));
    }
    if (recognize) {
        ShapeRecognizer recognizer;
        if (auto shape = recognizer.recognizePatterns(stroke.get(), 40)) {
            stroke = std::move(shape);
        }
    }
    Layer* layer = p->getSelectedLayer();
    const Element* element = stroke.get();
    layer->addElement(std::move(stroke));
    session->undo.addUndoAction(std::make_unique<InsertUndoAction>(p, layer, element));
    p->fireElementChanged(element);
    return 0;
}

void core_erase(int page, double x, double y, double halfSize, int wholeStrokes) {
    auto p = pageAt(page);
    if (!p) {
        return;
    }
    if (page != session->erasePage || !session->erase) {
        core_erase_end();
        session->eraser.halfEraserSize = halfSize;
        session->eraser.eraserType = wholeStrokes ? ERASER_TYPE_DELETE_STROKE : ERASER_TYPE_DEFAULT;
        session->erase = std::make_unique<EraseHandler>(&session->undo, session->doc.get(), p, &session->eraser,
                                                        &session->view);
        session->erasePage = page;
    }
    session->erase->erase(x, y);
}

void core_erase_end() {
    if (session && session->erase) {
        session->erase->finalize();
        session->erase.reset();
        session->erasePage = -1;
    }
}

int core_undo() {
    if (!session || !session->undo.canUndo()) {
        return 1;
    }
    session->undo.undo();
    return 0;
}

int core_redo() {
    if (!session || !session->undo.canRedo()) {
        return 1;
    }
    session->undo.redo();
    return 0;
}

int core_save(const char* path) {
    if (!session) {
        return 1;
    }
    core_erase_end();
    SaveHandler save;
    save.prepareSave(session->doc.get(), path);
    save.saveTo(path);
    error = save.getErrorMessage();
    return error.empty() ? 0 : 1;
}
