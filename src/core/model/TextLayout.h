#pragma once

#include "Text.h"

/// A shared map from UTF-8 byte offsets to positioned Pango lines. The buffer is
/// never rewritten to insert wrapping whitespace, including during IM preedit.
class TextLayout {
public:
    TextLayout(PangoLayout* source, double width, double spacing,
               const std::vector<xoj::util::Rectangle<double>>& obstacles, xoj::util::Point<double> offset = {0, 0});
    void draw(cairo_t* cr) const;
    Text::Boxes getBoxes() const;
    PangoRectangle indexToPos(int index) const;
    void xyToIndex(double x, double y, int& index, int& trailing) const;
    void indexToLineX(int index, int& line, int& x) const;
    bool lineXToIndex(int line, int x, int& index, int& trailing) const;

private:
    struct Line {
        xoj::util::GObjectSPtr<PangoLayout> layout;
        int start;
        int end;
        double x;
        double y;
        double baseline;
    };
    xoj::util::GObjectSPtr<PangoLayout> source;
    std::vector<Line> lines;
    double width;
};
