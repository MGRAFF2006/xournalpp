#include "Text.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>  // for move

#include <glib.h>  // for g_warning
#include <pango/pangocairo.h>

#include "model/AudioContent.h"  // for AudioContent
#include "model/Element.h"        // for ELEMENT_TEXT, Eleme...
#include "model/Font.h"           // for XojFont
#include "pdf/base/XojPdfPage.h"  // for XojPdfRectangle
#include "util/Rectangle.h"       // for Rectangle
#include "util/Stacktrace.h"      // for Stacktrace
#include "util/StringUtils.h"
#include "util/matrix/RectangleMultiply.h"
#include "util/raii/CStringWrapper.h"
#include "util/raii/GObjectSPtr.h"
#include "util/safe_casts.h"                      // for round_cast
#include "util/serializing/ObjectInputStream.h"   // for ObjectInputStream
#include "util/serializing/ObjectOutputStream.h"  // for ObjectOutputStream

#include "BackgroundConfig.h"
#include "TextLayout.h"
#include "XojPage.h"

using xoj::util::Rectangle;

Text::Text(): RectangularElement(ELEMENT_TEXT) {
    this->font.setName("Sans");
    this->font.setSize(12);
}

Text::~Text() = default;

auto Text::cloneText() const -> std::unique_ptr<Text> {
    auto text = std::make_unique<Text>();
    static_cast<RectangularElement&>(*text) = *this;
    static_cast<AudioContent&>(*text) = *this;

    text->font = this->font;
    text->text = this->text;
    text->inEditing = this->inEditing;
    text->wrapWidth = this->wrapWidth;
    text->align = this->align;
    text->justify = this->justify;
    text->followPage = followPage;
    text->flowAroundDrawings = flowAroundDrawings;
    text->pageLayout = pageLayout;

    return text;
}

auto Text::clone() const -> ElementPtr { return cloneText(); }

auto Text::getFont() -> XojFont& { return font; }
auto Text::getFont() const -> const XojFont& { return font; }

void Text::setFont(const XojFont& font) {
    this->font = font;
    sizeCalculated = false;
}

auto Text::getFontSize() const -> double { return font.getSize(); }

auto Text::getFontName() const -> std::string { return font.getName(); }

auto Text::getText() const -> const std::string& { return this->text; }

void Text::setText(std::string text) {
    this->text = std::move(text);
    sizeCalculated = false;
}

void Text::setWrap(double wrap) {
    this->wrapWidth = wrap;
    pageLayout.width.reset();
    sizeCalculated = false;
}

void Text::setAlignment(TextAlignment a) {
    this->align = a;
    sizeCalculated = false;
}

Text::Boxes Text::computeBoxesForLayout(PangoLayout* layout, double wrapWidth) {
    PangoRectangle box;
    pango_layout_get_extents(layout, nullptr, &box);

    xoj::util::Point<double> offset{static_cast<double>(box.x) / PANGO_SCALE, static_cast<double>(box.y) / PANGO_SCALE};

    Boxes res;

    res.effectiveBounds.width = static_cast<double>(box.width) / PANGO_SCALE;
    res.effectiveBounds.height = static_cast<double>(box.height) / PANGO_SCALE;
    res.effectiveBounds.x = offset.x;
    res.effectiveBounds.y = offset.y;

    if (wrapWidth != NO_WRAP) {
        res.theoreticalSize.width = wrapWidth;
    } else {
        res.theoreticalSize.width = res.effectiveBounds.width + offset.x;
    }
    res.theoreticalSize.height = res.effectiveBounds.height + offset.y;

    return res;
}

void Text::calcSize() const {
    auto boxes = createLayout().getBoxes();
    this->naturalSize = boxes.theoreticalSize;
    this->effectiveBounds = boxes.effectiveBounds;

    const auto& matrix = this->getTransformation();
    this->boundingBox = matrix * this->effectiveBounds;
    this->snappedBounds = matrix * xoj::util::Rectangle<double>{{0, 0}, this->naturalSize};

    this->sizeCalculated = true;
}

void Text::setInEditing(bool inEditing) { this->inEditing = inEditing; }

auto Text::createPangoLayout() const -> xoj::util::GObjectSPtr<PangoLayout> {
    xoj::util::GObjectSPtr<PangoContext> c(pango_font_map_create_context(pango_cairo_font_map_get_default()),
                                           xoj::util::adopt);
    pango_context_set_round_glyph_positions(c.get(), false);  // Avoid weird glyph positioning on small fonts
    xoj::util::GObjectSPtr<PangoLayout> layout(pango_layout_new(c.get()), xoj::util::adopt);

    const double width = getVisibleWrap();
    pango_layout_set_width(layout.get(), width == NO_WRAP ? -1 : round_cast<int>(width * PANGO_SCALE));

    pango_layout_set_wrap(layout.get(), followPage || flowAroundDrawings ? PANGO_WRAP_WORD_CHAR : PANGO_WRAP_WORD);
    pango_layout_set_justify(layout.get(), this->justify);
    pango_layout_set_alignment(layout.get(), this->align.toPango());

#if PANGO_VERSION_CHECK(1, 48, 5)  // see https://gitlab.gnome.org/GNOME/pango/-/issues/499
    pango_layout_set_line_spacing(layout.get(), 1.0);
#endif

    updatePangoFont(layout.get());

    return layout;
}

void Text::updatePangoFont(PangoLayout* layout) const {
    PangoFontDescription* desc = pango_font_description_from_string(this->getFontName().c_str());
    pango_font_description_set_absolute_size(desc, this->getFontSize() * PANGO_SCALE);

    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);
}

auto Text::isInEditing() const -> bool { return this->inEditing; }

void Text::serialize(ObjectOutputStream& out) const {
    out.writeObject("Text");

    this->RectangularElement::serialize(out);
    this->AudioContent::serialize(out);

    out.writeString(this->text);

    font.serialize(out);

    out.writeDouble(this->wrapWidth);
    out.writeInt(static_cast<int>(this->align));
    out.writeInt(static_cast<int>(justify) | (static_cast<int>(followPage) << 1) |
                 (static_cast<int>(flowAroundDrawings) << 2));

    out.endObject();
}

void Text::readSerialized(ObjectInputStream& in) {
    in.readObject("Text");

    this->RectangularElement::readSerialized(in);
    this->AudioContent::readSerialized(in);

    this->text = in.readString();

    font.readSerialized(in);

    this->wrapWidth = in.readDouble();
    this->align = static_cast<TextAlignment::Value>(in.readInt());
    this->align.validate();
    const int flags = in.readInt();
    justify = (flags & 1) != 0;
    followPage = (flags & 2) != 0;
    flowAroundDrawings = (flags & 4) != 0;

    in.endObject();
}

auto Text::findText(const std::string& search) const -> std::vector<XojPdfRectangle> {
    size_t patternLength = search.length();
    if (patternLength == 0) {
        return {};
    }

    auto layout = createLayout();
    // Folding does not depend on neighbours or language, so each byte can be traced back to its character
    auto fold = [](const char* from, const char* to) {
        auto part = xoj::util::OwnedCString::assumeOwnership(g_utf8_casefold(from, to - from));
        return std::string(part.get());
    };
    std::string folded;
    std::vector<int> starts, ends;
    for (const char* p = text.c_str(); *p;) {
        const char* next = g_utf8_next_char(p);
        const auto part = fold(p, next);
        folded += part;
        starts.insert(starts.end(), part.size(), static_cast<int>(p - text.c_str()));
        ends.insert(ends.end(), part.size(), static_cast<int>(next - text.c_str()));
        p = next;
    }
    std::string pattern;
    for (const char* p = search.c_str(); *p; p = g_utf8_next_char(p)) {
        pattern += fold(p, g_utf8_next_char(p));
    }
    if (pattern.empty()) {
        return {};
    }
    std::vector<XojPdfRectangle> list;
    for (size_t pos = folded.find(pattern); pos != std::string::npos; pos = folded.find(pattern, pos + 1)) {
        const int begin = starts[pos];
        const int end = ends[pos + pattern.size() - 1];
        Range match;
        for (int index = begin; index < end;) {
            auto r = layout.indexToPos(index);
            Rectangle<double> box{static_cast<double>(std::min(r.x, r.x + r.width)) / PANGO_SCALE,
                                  static_cast<double>(r.y) / PANGO_SCALE,
                                  static_cast<double>(std::abs(r.width)) / PANGO_SCALE,
                                  static_cast<double>(r.height) / PANGO_SCALE};
            auto b = getTransformation() * box;
            match.addPoint(b.x, b.y);
            match.addPoint(b.x + b.width, b.y + b.height);
            index = static_cast<int>(g_utf8_next_char(text.c_str() + index) - text.c_str());
        }
        list.emplace_back(match.minX, match.minY, match.maxX, match.maxY);
    }

    return list;
}

TextLayout Text::createLayout() const {
    auto layout = createPangoLayout();
    pango_layout_set_text(layout.get(), text.c_str(), static_cast<int>(text.size()));
    return createLayout(layout.get(), getVisibleWrap());
}

TextLayout Text::createLayout(PangoLayout* source, double width) const {
    return TextLayout(source, width, pageLayout.lineSpacing, pageLayout.obstacles, pageLayout.offset);
}

xoj::util::Point<double> Text::getVisibleOrigin(const XojPage& page) const {
    return getTransformation() * computePageLayout(page).offset;
}

void Text::setFollowPage(bool enabled) {
    if (followPage && !enabled) {
        // Leaving page alignment keeps the box at its current visible position and width.
        setTransformation(getTransformation().translate(pageLayout.offset.x, pageLayout.offset.y));
        setWrap(getVisibleWrap());
        pageLayout.offset = {0, 0};
        pageLayout.lineSpacing = 0;
    }
    followPage = enabled;
    sizeCalculated = false;
}

void Text::setFlowAroundDrawings(bool enabled) {
    if (flowAroundDrawings && !enabled) {
        if (pageLayout.lineSpacing == 0) {
            setWrap(getVisibleWrap());  // The width does not come from the ruling. Keep it.
        }
        pageLayout.obstacles.clear();
    }
    flowAroundDrawings = enabled;
    sizeCalculated = false;
}

auto Text::computePageLayout(const XojPage& page) const -> PageLayout {
    if (!followPage && !flowAroundDrawings) {
        return {};
    }
    const auto& matrix = getTransformation();
    const auto inverse = matrix.inverse();
    if (!std::isfinite(inverse.xx + inverse.xy + inverse.yx + inverse.yy + inverse.shift.x + inverse.shift.y)) {
        return {};  // Squeezed to a line or a point, there is nothing to lay out
    }

    PageLayout res;
    auto type = page.getBackgroundType();
    const bool ruled = type.format == PageTypeFormat::Ruled || type.format == PageTypeFormat::Lined;
    if (followPage && ruled && matrix.xy == 0 && matrix.yx == 0 && matrix.xx > 0 && matrix.yy > 0) {
        BackgroundConfig config(type.config);
        double spacing = 24;
        config.loadValue(background_config_strings::CFG_RASTER, spacing);
        if (!std::isfinite(spacing) || spacing <= 0)
            spacing = 24;
        double left = 20;
        double right = page.getWidth() - 20;
        if (type.format == PageTypeFormat::Lined) {
            double margin = 72;
            config.loadValue(background_config_strings::CFG_MARGIN, margin);
            if (std::isfinite(margin)) {
                if (margin < 0)
                    right = page.getWidth() + margin;
                else
                    left = margin;
            }
        }
        left = std::clamp(left, 0.0, std::max(0.0, page.getWidth() - 1));
        right = std::clamp(right, left + 1, std::max(left + 1, page.getWidth()));
        auto origin = matrix.shift;
        origin.x = std::clamp(origin.x, left, std::max(left, right - 2 * getFontSize() * matrix.xx));
        auto layout = createPangoLayout();
        const double baseline = static_cast<double>(pango_layout_get_baseline(layout.get())) / PANGO_SCALE * matrix.yy;
        const double first = 80;
        double rule = first + std::round((origin.y + baseline - first) / spacing) * spacing;
        rule = std::max(first, rule);
        origin.y = rule - baseline;
        res.lineSpacing = spacing / matrix.yy;
        res.width = (right - origin.x) / matrix.xx;
        res.offset = inverse * origin;
    } else if (flowAroundDrawings && wrapWidth == NO_WRAP) {
        res.width = std::max(1.0, page.getWidth() - matrix.shift.x - 20) / std::hypot(matrix.xx, matrix.yx);
    }
    if (flowAroundDrawings) {
        for (const auto* layer: page.getLayersView()) {
            if (!layer->isVisible())
                continue;
            for (const auto* element: layer->getElementsView()) {
                if (element->getType() != ELEMENT_STROKE && element->getType() != ELEMENT_IMAGE)
                    continue;
                auto b = element->getBoundingBox();
                constexpr double clearance = 4;
                b.x -= clearance;
                b.y -= clearance;
                b.width += 2 * clearance;
                b.height += 2 * clearance;
                auto local = inverse * b;
                local.x -= res.offset.x;
                local.y -= res.offset.y;
                // Only what can touch a row of this text
                if (local.y + local.height > 0 && local.x + local.width > 0 &&
                    local.x < res.width.value_or(wrapWidth)) {
                    res.obstacles.push_back(local);
                }
            }
        }
    }
    return res;
}

bool Text::updateLayoutContext(const XojPage& page) {
    auto layout = computePageLayout(page);
    if (layout == pageLayout) {
        return false;
    }
    pageLayout = std::move(layout);
    sizeCalculated = false;
    return true;
}
