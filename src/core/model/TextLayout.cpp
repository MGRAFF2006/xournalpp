#include "TextLayout.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#include <pango/pangocairo.h>

#include "util/raii/CairoWrappers.h"
#include "util/safe_casts.h"

using xoj::util::Rectangle;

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
    const double step = spacing > 0 ? std::ceil(height / spacing) * spacing : height;
    const double available = width > 0 ? width : 500;
    double y = 0;
    int offset = 0;
    do {
        // Use the widest clear interval on this row. A fully blocked row is
        // skipped; the text resumes below the drawing without changing bytes.
        std::vector<std::pair<double, double>> spans{{0, available}};
        for (const auto& box: obstacles) {
            if (box.y >= y + height || box.y + box.height <= y) {
                continue;
            }
            std::vector<std::pair<double, double>> clear;
            for (auto [left, right]: spans) {
                if (box.x > left)
                    clear.emplace_back(left, std::min(right, box.x));
                if (box.x + box.width < right)
                    clear.emplace_back(std::max(left, box.x + box.width), right);
            }
            spans = std::move(clear);
        }
        auto best = std::max_element(spans.begin(), spans.end(),
                                     [](auto a, auto b) { return a.second - a.first < b.second - b.first; });
        if (best == spans.end() || best->second - best->first < std::min(available, height)) {
            double bottom = std::numeric_limits<double>::infinity();
            for (const auto& box: obstacles) {
                if (box.y < y + height && box.y + box.height > y)
                    bottom = std::min(bottom, box.y + box.height);
            }
            y = std::ceil(bottom / step) * step;
            continue;
        }
        auto layout = xoj::util::GObjectSPtr<PangoLayout>(pango_layout_copy(src), xoj::util::adopt);
        pango_layout_set_width(layout.get(), round_cast<int>((best->second - best->first) * PANGO_SCALE));
        pango_layout_set_wrap(layout.get(), PANGO_WRAP_WORD_CHAR);
        // ponytail: suffix shaping is quadratic within a single paragraph;
        // use bounded shaping windows if long paragraphs become a bottleneck.
        // Only shape the current paragraph. Keeping following paragraphs in
        // every row's layout would make long notes needlessly expensive.
        const char* paragraphEnd = std::strchr(text + offset, '\n');
        const int remaining = paragraphEnd ? static_cast<int>(paragraphEnd - text - offset + 1) : length - offset;
        pango_layout_set_text(layout.get(), text + offset, remaining);
        if (auto* attrs = pango_layout_get_attributes(src)) {
            auto* slice = pango_attr_list_copy(attrs);
            pango_attr_list_update(slice, 0, offset, 0);
            pango_layout_set_attributes(layout.get(), slice);
            pango_attr_list_unref(slice);
        }
        auto* first = pango_layout_get_line_readonly(layout.get(), 0);
        auto* next = pango_layout_get_line_readonly(layout.get(), 1);
        const int consumed = next ? next->start_index : remaining;
        int x = 0;
        // This includes alignment and the automatic paragraph direction.
        pango_layout_line_index_to_x(first, first->start_index, false, &x);
        PangoRectangle pos;
        pango_layout_index_to_pos(layout.get(), 0, &pos);
        const double lineX = best->first + static_cast<double>(pos.x - x) / PANGO_SCALE;
        lines.push_back({std::move(layout), offset, offset + first->length, lineX, y, baseline});
        offset += consumed;
        y += step;
        if (!next)
            break;
    } while (offset <= length);
    for (auto& line: lines) {
        line.x += origin.x;
        line.y += origin.y;
    }
    this->width += origin.x;
}

void TextLayout::draw(cairo_t* cr) const {
    if (lines.empty()) {
        pango_cairo_show_layout(cr, source.get());
        return;
    }
    for (const auto& line: lines) {
        cairo_move_to(cr, line.x, line.y + line.baseline);
        pango_cairo_show_layout_line(cr, pango_layout_get_line_readonly(line.layout.get(), 0));
    }
}

Text::Boxes TextLayout::getBoxes() const {
    if (lines.empty())
        return Text::computeBoxesForLayout(source.get(), width);
    Rectangle<double> bounds;
    bool first = true;
    for (const auto& line: lines) {
        PangoRectangle r;
        pango_layout_line_get_extents(pango_layout_get_line_readonly(line.layout.get(), 0), nullptr, &r);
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

PangoRectangle TextLayout::indexToPos(int index) const {
    PangoRectangle r{};
    if (lines.empty()) {
        pango_layout_index_to_pos(source.get(), index, &r);
        return r;
    }
    const Line* target = &lines.front();
    for (const auto& line: lines) {
        if (line.start > index)
            break;
        target = &line;
    }
    pango_layout_index_to_pos(target->layout.get(), std::clamp(index - target->start, 0, target->end - target->start),
                              &r);
    // index_to_pos may choose the next Pango line at a soft wrap. Query x on
    // the first line instead, and keep the row chosen by our global mapping.
    int x;
    pango_layout_line_index_to_x(pango_layout_get_line_readonly(target->layout.get(), 0),
                                 std::clamp(index - target->start, 0, target->end - target->start), false, &x);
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
    line = 0;
    for (size_t i = 0; i < lines.size() && lines[i].start <= index; ++i) line = static_cast<int>(i);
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
    pango_layout_line_x_to_index(pango_layout_get_line_readonly(row.layout.get(), 0),
                                 x - round_cast<int>(row.x * PANGO_SCALE), &index, &trailing);
    index += row.start;
    return true;
}
