#include "TextSession.h"

#include <algorithm>  // for clamp, minmax
#include <ranges>     // for views::reverse
#include <utility>    // for move

#include <glib.h>              // for g_utf8_offset_to_pointer
#include <pango/pangocairo.h>  // for pango_cairo_update_layout

#include "model/Document.h"
#include "model/Layer.h"
#include "model/XojPage.h"
#include "undo/DeleteUndoAction.h"
#include "undo/InsertUndoAction.h"
#include "undo/TextBoxUndoAction.h"
#include "util/Matrix.h"
#include "util/raii/CairoWrappers.h"  // for CairoSaveGuard
#include "util/safe_casts.h"          // for round_cast, as_unsigned

TextSession::TextSession(const PageRef& page, std::unique_ptr<Text> text, Color selectionColor):
        page(page),
        text(std::move(text)),
        selectionColor(selectionColor),
        content(this->text->getText()),
        pangoLayout(this->text->createPangoLayout()) {
    this->text->updateLayoutContext(*page);
    wrapWidth = this->text->getVisibleWrap();
}

TextSession::TextSession(const PageRef& page, Text* original, Color selectionColor):
        TextSession(page, original->cloneText(), selectionColor) {
    this->original = original;
    original->setInEditing(true);
}

TextSession::~TextSession() = default;

Text* TextSession::findText(const PageRef& page, double x, double y) {
    for (auto&& e: page->getSelectedLayer()->getElements() | std::views::reverse) {
        if (e->getType() == ELEMENT_TEXT && e->hasBoundingBoxContaining(x, y)) {
            return dynamic_cast<Text*>(e.get());
        }
    }
    return nullptr;
}

void TextSession::setContent(std::string newContent) {
    content = std::move(newContent);
    setCursor(cursor, anchor);
    layout.reset();
}

void TextSession::setCursor(int newCursor, int newAnchor) {
    const int size = static_cast<int>(content.size());
    const bool visible = cursor != anchor || newCursor != newAnchor || !preedit.empty();
    cursor = std::clamp(newCursor, 0, size);
    anchor = std::clamp(newAnchor, 0, size);
    if (visible) {
        layout.reset();
    }
}

void TextSession::setPreedit(std::string newPreedit, xoj::util::PangoAttrListSPtr attributes, int newCursor) {
    preedit = std::move(newPreedit);
    preeditAttributes = std::move(attributes);
    preeditCursor = newCursor;
    layout.reset();
}

void TextSession::styleChanged() {
    text->updatePangoFont(pangoLayout.get());
    text->updateLayoutContext(*page);
    resetWrapWidth();
}

bool TextSession::pageChanged() {
    if (!text->updateLayoutContext(*page)) {
        return false;
    }
    resetWrapWidth();
    return true;
}

void TextSession::tryWrapWidth(double width) {
    wrapWidth = width;
    layout.reset();
}

void TextSession::keepWrapWidth() { text->setWrap(wrapWidth); }

void TextSession::resetWrapWidth() { tryWrapWidth(text->getVisibleWrap()); }

const TextLayout& TextSession::getLayout() const {
    auto* pl = pangoLayout.get();
    const auto serial = pango_context_get_serial(pango_layout_get_context(pl));
    if (layout && serial == contextSerial) {
        return *layout;
    }
    contextSerial = serial;
    pango_layout_set_width(pl, wrapWidth == Text::NO_WRAP ? -1 : round_cast<int>(wrapWidth * PANGO_SCALE));
    pango_layout_set_wrap(
            pl, text->getFollowPage() || text->getFlowAroundDrawings() ? PANGO_WRAP_WORD_CHAR : PANGO_WRAP_WORD);
    pango_layout_set_justify(pl, text->getJustify());
    pango_layout_set_alignment(pl, text->getAlign().toPango());

    xoj::util::PangoAttrListSPtr attributes(pango_attr_list_new(), xoj::util::adopt);
    if (!preedit.empty()) {
        std::string shown = content;
        shown.insert(static_cast<size_t>(cursor), preedit);
        if (preeditAttributes) {
            pango_attr_list_splice(attributes.get(), preeditAttributes.get(), cursor, static_cast<int>(preedit.size()));
        }
        pango_layout_set_text(pl, shown.c_str(), static_cast<int>(shown.size()));
    } else {
        if (cursor != anchor) {
            const auto color = Util::argb_to_ColorU16(selectionColor);
            PangoAttribute* background = pango_attr_background_new(color.red, color.green, color.blue);
            const auto [from, to] = std::minmax(cursor, anchor);
            background->start_index = as_unsigned(from);
            background->end_index = as_unsigned(to);
            pango_attr_list_insert(attributes.get(), background);  // takes ownership
        }
        pango_layout_set_text(pl, content.c_str(), static_cast<int>(content.size()));
    }
    pango_layout_set_attributes(pl, attributes.get());
    layout = std::make_unique<TextLayout>(text->createLayout(pl, wrapWidth));
    return *layout;
}

PangoLayout* TextSession::getPangoLayout() const {
    getLayout();
    return pangoLayout.get();
}

Range TextSession::getBounds() const {
    const auto boxes = getBoxes();
    auto bounds = boxes.effectiveBounds;
    bounds.width = std::max(bounds.width, boxes.theoreticalSize.width);
    return Range(text->getTransformation() * bounds);
}

Range TextSession::getCursorBox(bool wholeCharacter) const {
    const int offset = cursor + (preedit.empty() ? 0 : preeditCursor);
    const PangoRectangle rect = getLayout().indexToPos(offset);
    const double ratio = 1.0 / PANGO_SCALE;
    // rect.width can be negative, e.g. for languages written from right to left
    Range res(rect.x * ratio, rect.y * ratio);
    res.addPoint((rect.x + (wholeCharacter ? rect.width : 0.0)) * ratio, (rect.y + rect.height) * ratio);
    return res;
}

/// Pango gives a character and, past its middle, how many characters lie before its end
static int behind(const std::string& content, int index, int trailing) {
    const char* p = content.c_str() + std::clamp(index, 0, static_cast<int>(content.size()));
    for (; trailing > 0 && *p; --trailing) {
        p = g_utf8_next_char(p);
    }
    return static_cast<int>(p - content.c_str());
}

int TextSession::findPlace(double x, double y) const {
    const auto p = text->getTransformation().inverse() * xoj::util::Point<double>(x, y);
    int index = 0;
    int trailing = 0;
    getLayout().xyToIndex(p.x, p.y, index, trailing);
    const int length = static_cast<int>(preedit.size());
    if (length != 0 && index >= cursor) {
        if (index < cursor + length) {
            return cursor;
        }
        index -= length;
    }
    return behind(content, index, trailing);
}

void TextSession::rememberLine() { getLayout().indexToLineX(cursor, line, lineX); }

std::optional<int> TextSession::moveLines(int count) {
    int index = 0;
    int trailing = 0;
    if (line + count < 0 || !getLayout().lineXToIndex(line + count, lineX, index, trailing)) {
        return std::nullopt;
    }
    line += count;
    return behind(content, index, trailing);
}

void TextSession::adaptTo(cairo_t* cr) const {
    Target now;
    cairo_get_matrix(cr, &now.matrix);
    now.options.reset(cairo_font_options_create());
    cairo_surface_get_font_options(cairo_get_target(cr), now.options.get());
    Target own;
    own.options.reset(cairo_font_options_create());
    cairo_get_font_options(cr, own.options.get());
    cairo_font_options_merge(now.options.get(), own.options.get());
    if (target.options && cairo_font_options_equal(target.options.get(), now.options.get()) &&
        target.matrix.xx == now.matrix.xx && target.matrix.xy == now.matrix.xy && target.matrix.yx == now.matrix.yx &&
        target.matrix.yy == now.matrix.yy) {
        return;  // All rows would have to be laid out again
    }
    target = std::move(now);
    pango_cairo_update_layout(cr, pangoLayout.get());
    pango_context_set_matrix(pango_layout_get_context(pangoLayout.get()), nullptr);
}

void TextSession::draw(cairo_t* cr) const {
    xoj::util::CairoSaveGuard guard(cr);
    Util::cairo_set_source_rgbi(cr, text->getColor());
    text->getTransformation().transformCairo(cr);
    adaptTo(cr);
    getLayout().draw(cr);
}

void TextSession::updateContent() { text->setText(content); }

bool TextSession::looksSame(const Text& a, const Text& b) {
    return a.getText() == b.getText() && a.getFont() == b.getFont() && a.getColor() == b.getColor() &&
           a.getTransformation() == b.getTransformation() && a.getWrap() == b.getWrap() &&
           a.getAlign() == b.getAlign() && a.getJustify() == b.getJustify() &&
           a.getFollowPage() == b.getFollowPage() && a.getFlowAroundDrawings() == b.getFlowAroundDrawings();
}

TypedText TextSession::getTypedText() const {
    // The same decisions as in finish()
    const Layer* layer = page->getSelectedLayer();
    const bool replace = original && layer->indexOf(original) != Element::InvalidIndex;
    std::shared_ptr<Text> now = text->cloneText();
    now->setText(content);
    if (replace ? looksSame(*now, *original) : content.empty()) {
        return {};
    }
    return {layer, replace ? original : nullptr, text.get(), std::move(now)};
}

UndoActionPtr TextSession::finish(Document& doc) {
    updateContent();
    Layer* layer = page->getSelectedLayer();
    bool replace = false;
    // It is gone if its layer was removed meanwhile
    if (original && layer->indexOf(original) != Element::InvalidIndex) {
        if (looksSame(*text, *original)) {
            original->setInEditing(false);
            page->fireElementChanged(original);
            return nullptr;
        }
        if (content.empty()) {
            doc.lock();
            auto [element, position] = layer->removeElement(original);
            original->setInEditing(false);
            doc.unlock();
            page->fireElementChanged(original);
            auto undo = std::make_unique<DeleteUndoAction>(page, true);
            undo->addElement(layer, std::move(element), position);
            return undo;
        }
        replace = true;
    }
    if (content.empty()) {
        return nullptr;
    }

    Text* added = text.get();
    ElementPtr old;
    // In one go, so that an autosave finds one of both
    doc.lock();
    if (replace) {
        old = layer->removeElement(original).e;
        original->setInEditing(false);
    }
    layer->addElement(std::move(text));
    doc.unlock();
    page->fireElementChanged(added);
    if (old) {
        return std::make_unique<TextBoxUndoAction>(page, layer, added, std::move(old));
    }
    return std::make_unique<InsertUndoAction>(page, layer, added);
}
