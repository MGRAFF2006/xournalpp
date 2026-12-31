/*
 * Xournal++
 *
 * The points of shapes that are drawn from one place to another
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <utility>  // for pair
#include <vector>   // for vector

#include "model/Point.h"  // for Point
#include "util/Range.h"   // for Range

namespace ShapePoints {
/// The points in drawing order, and the area that they cover, without the width of the line
using Shape = std::pair<std::vector<Point>, Range>;

/// width and height can be negative. With equal, both are made as long as the longer one.
Shape rectangle(const Point& start, double width, double height, bool equal, bool fromCenter);
Shape ellipse(const Point& start, double width, double height, bool equal, bool fromCenter);
/// Two lines with a right angle, at the start or below it
Shape axes(const Point& start, double width, double height, bool equal, bool crossAtStart);
Shape arrow(const Point& start, const Point& end, double thickness, bool doubleEnded);
/// A smooth curve through the knots. It leaves each one along its tangent, and arrives against it. A corner has none.
std::vector<Point> curve(const std::vector<Point>& knots, const std::vector<Point>& tangents);
}  // namespace ShapePoints
