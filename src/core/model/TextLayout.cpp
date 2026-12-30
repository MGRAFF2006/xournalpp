#include "TextLayout.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <pango/pangocairo.h>

#include "util/raii/CairoWrappers.h"
#include "util/safe_casts.h"

using xoj::util::Rectangle;

/// Whether a new word begins at this byte. In a very long word without spaces every character counts.
static bool isWordStart(const char* text, int index) {
    const auto c = static_cast<unsigned char>(text[index]);
    const bool characterStart = (c & 0xC0U) != 0x80U;
    return characterStart && (text[index - 1] == ' ' || index % 512 == 0 || c >= 0x80U);
}

TextLayout::TextLayout(PangoLayout* src, double width, double spacing, const std::vector<Rectangle<double>>& obstacles,
                       xoj::util::Point<double> origin):
        source(src, xoj::util::ref), width(width) {
    if (spacing <= 0 && obstacles.empty()) {
        return;
    }
    const char* text = pango_layout_get_text(src);
    const int length = static_cast<int>(std::strlen(text));
    auto probe = xoj::util::GObjectSPtr<PangoLayout>(pango_layout_copy(src), xoj::util::adopt);
    pango_layout_set_text(probe.get(), "Mg", -1);
    PangoRectangle logical;
    pango_layout_get_extents(probe.get(), nullptr, &logical);
    const double height = std::max(1.0, static_cast<double>(logical.height) / PANGO_SCALE);
    const double baseline = static_cast<double>(pango_layout_get_baseline(probe.get())) / PANGO_SCALE;
    pango_layout_set_text(probe.get(), "", 0);  // Rows are made from this copy, which has no long text to copy again
    const double step = spacing > 0 ? std::ceil(height / spacing) * spacing : height;
    const double available = width > 0 ? width : 500;
    // Rows are counted, as sums of fractions would drift off the page's lines
    int row = 0;
    int offset = 0;
    int paragraphEnd = 0;  // Behind the line break
    // What was shaped last. Its lines serve as rows until there is more or less place.
    xoj::util::GObjectSPtr<PangoLayout> layout;
    int layoutWidth = 0;
    int layoutStart = 0;
    int layoutEnd = 0;
    int number = 0;
    auto getLine = [&](int n) { return pango_layout_get_line_readonly(layout.get(), n); };
    // A row is final once more than one row follows it. Pango may give the last space of what was shaped its own row.
    auto isFinal = [&]() { return getLine(number + 2) || layoutEnd == paragraphEnd; };
    while (offset <= length) {
        const double y = row * step;
        // Use the widest clear interval on this row. A fully blocked row is
        // skipped; the text resumes below the drawing without changing bytes.
        std::vector<std::pair<double, double>> spans{{0, available}};
        double bottom = std::numeric_limits<double>::infinity();
        for (const auto& box: obstacles) {
            if (box.y >= y + height || box.y + box.height <= y) {
                continue;
            }
            bottom = std::min(bottom, box.y + box.height);
            std::vector<std::pair<double, double>> clear;
            for (auto [left, right]: spans) {
                if (box.x > left) {
                    clear.emplace_back(left, std::min(right, box.x));
                }
                if (box.x + box.width < right) {
                    clear.emplace_back(std::max(left, box.x + box.width), right);
                }
            }
            spans = std::move(clear);
        }
        auto best = std::max_element(spans.begin(), spans.end(),
                                     [](auto a, auto b) { return a.second - a.first < b.second - b.first; });
        if (best == spans.end() || best->second - best->first < std::min(available, height)) {
            // At least one row further, whatever rounding makes of the division
            row = std::max(row + 1, static_cast<int>(std::ceil(std::min(bottom / step, 1e6))));
            if (row >= 1e6) {
                break;  // Something reaches down endlessly. There is no place for the rest of the text.
            }
            continue;
        }
        const double rowWidth = best->second - best->first;

        const int pangoWidth = round_cast<int>(rowWidth * PANGO_SCALE);

        if (offset >= paragraphEnd) {
            const char* lineBreak = std::strchr(text + offset, '\n');
            paragraphEnd = lineBreak ? static_cast<int>(lineBreak - text + 1) : length;
            layout.reset();
        }
        if (!layout || layoutWidth != pangoWidth || !isFinal()) {
            // Shape what fills a few rows, not the whole rest of the paragraph
            const char* start = text + offset;
            const int remaining = paragraphEnd - offset;
            int shaped = std::min(remaining, 64 + static_cast<int>(16 * rowWidth / height));
            layoutWidth = pangoWidth;
            layoutStart = offset;
            number = 0;
            while (true) {
                while (shaped < remaining && !isWordStart(start, shaped)) {
                    ++shaped;
                }
                layoutEnd = offset + shaped;
                layout.reset(pango_layout_copy(probe.get()), xoj::util::adopt);
                pango_layout_set_width(layout.get(), pangoWidth);
                pango_layout_set_wrap(layout.get(), PANGO_WRAP_WORD_CHAR);
                pango_layout_set_text(layout.get(), start, shaped);
                if (auto* attrs = pango_layout_get_attributes(src)) {
                    auto* slice = pango_attr_list_copy(attrs);
                    pango_attr_list_update(slice, 0, offset, 0);
                    pango_layout_set_attributes(layout.get(), slice);
                    pango_attr_list_unref(slice);
                }
                if (isFinal()) {
                    break;
                }
                shaped = std::min(remaining, 2 * shaped);
            }
        }
        auto* line = getLine(number);
        const auto* next = getLine(number + 1);
        int x = 0;
        // This includes alignment and the automatic paragraph direction.
        pango_layout_line_index_to_x(line, line->start_index, false, &x);
        PangoRectangle pos;
        pango_layout_index_to_pos(layout.get(), line->start_index, &pos);
        const double lineX = best->first + static_cast<double>(pos.x - x) / PANGO_SCALE;
        lines.push_back({layout, line, layoutStart, offset, lineX, y, baseline});
        ++number;
        ++row;
        if (!next) {
            break;  // A line break always has a next line, so this was the last paragraph
        }
        offset = layoutStart + next->start_index;
    }
    for (auto& line: lines) {
        line.x += origin.x;
        line.y += origin.y;
    }
    this->width += origin.x;
}

void TextLayout::draw(cairo_t* cr) const {
    if (lines.empty()) {
        cairo_move_to(cr, 0, 0);
        pango_cairo_show_layout(cr, source.get());
    }
    for (const auto& line: lines) {
        cairo_move_to(cr, line.x, line.y + line.baseline);
        pango_cairo_show_layout_line(cr, line.line);
    }
    cairo_new_path(cr);  // Restoring the context keeps the current point, where the next element would start
}

Text::Boxes TextLayout::getBoxes() const {
    if (lines.empty())
        return Text::computeBoxesForLayout(source.get(), width);
    Rectangle<double> bounds;
    bool first = true;
    for (const auto& line: lines) {
        PangoRectangle r;
        pango_layout_line_get_extents(line.line, nullptr, &r);
        Rectangle<double> b{line.x + static_cast<double>(r.x) / PANGO_SCALE,
                            line.y + line.baseline + static_cast<double>(r.y) / PANGO_SCALE,
                            static_cast<double>(r.width) / PANGO_SCALE, static_cast<double>(r.height) / PANGO_SCALE};
        if (first) {
            bounds = b;
            first = false;
        } else {
            const double right = std::max(bounds.x + bounds.width, b.x + b.width);
            const double bottom = std::max(bounds.y + bounds.height, b.y + b.height);
            bounds.x = std::min(bounds.x, b.x);
            bounds.y = std::min(bounds.y, b.y);
            bounds.width = right - bounds.x;
            bounds.height = bottom - bounds.y;
        }
    }
    return {{width > 0 ? width : bounds.x + bounds.width, bounds.y + bounds.height}, bounds};
}

size_t TextLayout::lineOf(int index) const {
    auto next = std::upper_bound(lines.begin(), lines.end(), index, [](int i, const Line& l) { return i < l.start; });
    return next == lines.begin() ? 0 : static_cast<size_t>(next - lines.begin()) - 1;
}

PangoRectangle TextLayout::indexToPos(int index) const {
    PangoRectangle r{};
    if (lines.empty()) {
        pango_layout_index_to_pos(source.get(), index, &r);
        return r;
    }
    const Line* target = &lines[lineOf(index)];
    const int first = target->line->start_index;
    const int local = std::clamp(index - target->layoutStart, first, first + target->line->length);
    pango_layout_index_to_pos(target->layout.get(), local, &r);
    // index_to_pos may choose the next Pango line at a soft wrap. Query x on
    // the row's line instead, and keep the row chosen by our global mapping.
    int x;
    pango_layout_line_index_to_x(target->line, local, false, &x);
    r.x = x + round_cast<int>(target->x * PANGO_SCALE);
    r.y = round_cast<int>(target->y * PANGO_SCALE);
    return r;
}

void TextLayout::xyToIndex(double x, double y, int& index, int& trailing) const {
    if (lines.empty()) {
        pango_layout_xy_to_index(source.get(), round_cast<int>(x * PANGO_SCALE), round_cast<int>(y * PANGO_SCALE),
                                 &index, &trailing);
        return;
    }
    auto it = std::min_element(lines.begin(), lines.end(), [y](const auto& a, const auto& b) {
        return std::abs(y - a.y - a.baseline / 2) < std::abs(y - b.y - b.baseline / 2);
    });
    lineXToIndex(static_cast<int>(it - lines.begin()), round_cast<int>(x * PANGO_SCALE), index, trailing);
}

void TextLayout::indexToLineX(int index, int& line, int& x) const {
    if (lines.empty()) {
        pango_layout_index_to_line_x(source.get(), index, false, &line, &x);
        return;
    }
    line = static_cast<int>(lineOf(index));
    x = indexToPos(index).x;
}

bool TextLayout::lineXToIndex(int number, int x, int& index, int& trailing) const {
    if (lines.empty()) {
        auto* line = pango_layout_get_line_readonly(source.get(), number);
        if (!line)
            return false;
        pango_layout_line_x_to_index(line, x, &index, &trailing);
        return true;
    }
    if (number < 0 || static_cast<size_t>(number) >= lines.size())
        return false;
    const auto& row = lines[number];
    pango_layout_line_x_to_index(row.line, x - round_cast<int>(row.x * PANGO_SCALE), &index, &trailing);
    index += row.layoutStart;
    return true;
}
