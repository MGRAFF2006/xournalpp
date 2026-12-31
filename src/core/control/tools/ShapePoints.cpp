#include "ShapePoints.h"

#include <algorithm>  // for max, minmax_element, transform
#include <cmath>      // for abs, cos, sin, atan2, hypot, M_PI
#include <iterator>   // for next, back_inserter

#include "model/SplineSegment.h"  // for SplineSegment
#include "util/Assert.h"  // for xoj_assert

auto ShapePoints::rectangle(const Point& start, double width, double height, bool equal, bool fromCenter) -> Shape {
    if (equal) {
        // make square
        int signW = width > 0 ? 1 : -1;
        int signH = height > 0 ? 1 : -1;
        width = std::max(width * signW, height * signH) * signW;
        height = (width * signW) * signH;
    }

    Point p1;
    if (!fromCenter) {
        p1 = start;
    } else {
        // Control is down - drawing from center
        p1 = Point(start.x - width, start.y - height);
    }

    Point p2 = Point(start.x + width, start.y + height);

    Range rg(p1.x, p1.y);
    rg.addPoint(p2.x, p2.y);

    return {{p1, {p1.x, p2.y}, p2, {p2.x, p1.y}, p1}, rg};
}

auto ShapePoints::ellipse(const Point& start, double width, double height, bool equal, bool fromCenter) -> Shape {
    if (equal) {
        // make circle
        width = (fromCenter) ? std::hypot(width, height) :
                                     std::copysign(std::max(std::abs(width), std::abs(height)), width);
        height = std::copysign(width, height);
    }

    double radiusX = 0;
    double radiusY = 0;
    double center_x = 0;
    double center_y = 0;

    if (!fromCenter) {
        radiusX = 0.5 * width;
        radiusY = 0.5 * height;
        center_x = start.x + radiusX;
        center_y = start.y + radiusY;
    } else {
        // control key down, draw centered at cursor
        radiusX = width;
        radiusY = height;
        center_x = start.x;
        center_y = start.y;
    }

    /*
     * Set resolution depending on the radius (heuristic)
     */
    auto nbPtsPerQuadrant =
            static_cast<unsigned int>(std::ceil(5 + 0.3 * (std::abs(radiusX) + std::abs(radiusY))));
    const double stepAngle = M_PI_2 / nbPtsPerQuadrant;

    std::pair<std::vector<Point>, Range> res;
    std::vector<Point>& shape = res.first;

    /*
     * This call to reserve() makes the calls to std::transform() below safe.
     * DO NOT REMOVE
     * NB: the +1 is necessary to add a copy of the first point and close the ellipse.
     */
    shape.reserve(4 * nbPtsPerQuadrant + 1);

    shape.emplace_back(center_x + radiusX, center_y);
    for (unsigned int j = 1U; j < nbPtsPerQuadrant; j++) {
        const double tgtAngle = stepAngle * j;
        const double centerAngle = 0.25 * (std::atan2(std::abs(radiusY) * std::sin(tgtAngle), std::abs(radiusX) * std::cos(tgtAngle))) + 0.75 * tgtAngle;
        double xp = center_x + radiusX * std::cos(centerAngle);
        double yp = center_y + radiusY * std::sin(centerAngle);
        shape.emplace_back(xp, yp);
    }
    shape.emplace_back(center_x, center_y + radiusY);

    // The following std::transform() are only safe because no reallocations will happen (see reserve() above).
    // Symmetry for second quadrant
    xoj_assert(shape.capacity() >= 2 * shape.size() - 1);
    std::transform(std::next(shape.rbegin()), shape.rend(), std::back_inserter(shape),
                   [&](const Point& p) { return Point(2 * center_x - p.x, p.y); });

    // Symmetry for the second half
    xoj_assert(shape.capacity() >= 2 * shape.size() - 1);
    std::transform(std::next(shape.rbegin()), shape.rend(), std::back_inserter(shape),
                   [&](const Point& p) { return Point(p.x, 2 * center_y - p.y); });

    Range rg(center_x + radiusX, center_y + radiusY);
    rg.addPoint(center_x - radiusX, center_y - radiusY);
    res.second = rg;

    return res;
}

auto ShapePoints::axes(const Point& start, double width, double height, bool equal, bool crossAtStart) -> Shape {
    if (equal) {
        // make square
        int signW = width > 0 ? 1 : -1;
        int signH = height > 0 ? 1 : -1;
        width = std::max(width * signW, height * signH) * signW;
        height = (width * signW) * signH;
    }

    const Point& p1 = start;

    Range rg(p1.x, p1.y);
    rg.addPoint(p1.x + width, p1.y + height);

    if (!crossAtStart) {
        // draw out from starting point
        return {{p1, Point(p1.x, p1.y + height), Point(p1.x + width, p1.y + height)}, rg};
    } else {
        // Control is down
        return {{Point(p1.x, p1.y + height), p1, Point(p1.x + width, p1.y)}, rg};
    }
}

auto ShapePoints::arrow(const Point& start, const Point& end, double thickness, bool doubleEnded) -> Shape {
    const double lineLength = std::hypot(end.x - start.x, end.y - start.y);
    const double slimness = lineLength / thickness;

    // We've now computed the line points for the arrow
    // so we just have to build the head:
    // arrowDist is the distance between the line's and the arrow's tips
    // delta is the angle between each arrow leg and the line

    // an appropriate opening angle 2*delta is Pi/3 radians for an arrow shape
    double delta = M_PI / 6.0;
    // We use different slimness regimes for proper sizing:
    const double THICK1 = 7, THICK3 = 1.6;
    const double LENGTH2 = 0.4, LENGTH4 = (doubleEnded ? 0.5 : 0.8);
    // set up the size of the arrow head to be THICK1 x the thickness of the line
    double arrowDist = thickness * THICK1;
    // but not too large compared to the line length
    if (slimness >= THICK1 / LENGTH2) {
        // arrow head is not too long compared to the line length (regime 1)
    } else if (slimness >= THICK3 / LENGTH2) {
        // arrow head is not too short compared to the thickness (regime 2)
        arrowDist = lineLength * LENGTH2;
    } else if (slimness >= THICK3 / LENGTH4) {
        // arrow head is not too thick compared to the line length (regime 3)
        arrowDist = thickness * THICK3;
        // help visibility by widening the angle
        delta = (1 + (slimness - THICK3 / LENGTH2) / (THICK3 / LENGTH4 - THICK3 / LENGTH2)) *  M_PI / 6.0;
        // which allows to shorten the tips and keep the horizonzal distance
        arrowDist *= sin(M_PI / 6.0) / sin(delta);
    } else {
        // shrinking down gracefully (regime 4)
        arrowDist = lineLength * LENGTH4;
        delta = M_PI / 3.0;
        arrowDist *= sin(M_PI / 6.0) / sin(M_PI / 3.0);
    }

    const double angle = atan2(end.y - start.y, end.x - start.x);

    std::pair<std::vector<Point>, Range> res; // members initialised below
    std::vector<Point>& shape = res.first;

    shape.reserve(doubleEnded ? 10 : 6);

    shape.emplace_back(start);

    if (doubleEnded) {
        shape.emplace_back(start.x + arrowDist * cos(angle + delta),
                           start.y + arrowDist * sin(angle + delta));
        shape.emplace_back(start);
        shape.emplace_back(start.x + arrowDist * cos(angle - delta),
                           start.y + arrowDist * sin(angle - delta));
        shape.emplace_back(start);
    }

    shape.emplace_back(end);
    shape.emplace_back(end.x - arrowDist * cos(angle + delta), end.y - arrowDist * sin(angle + delta));
    shape.emplace_back(end);
    shape.emplace_back(end.x - arrowDist * cos(angle - delta), end.y - arrowDist * sin(angle - delta));
    shape.emplace_back(end);

    auto [minX, maxX] = std::minmax_element(shape.begin(), shape.end(), [](auto& p, auto& q) { return p.x < q.x; });
    auto [minY, maxY] = std::minmax_element(shape.begin(), shape.end(), [](auto& p, auto& q) { return p.y < q.y; });
    res.second = Range(minX->x, minY->y, maxX->x, maxY->y);

    return res;
}

auto ShapePoints::curve(const std::vector<Point>& knots, const std::vector<Point>& tangents) -> std::vector<Point> {
    xoj_assert(!knots.empty() && knots.size() == tangents.size());

    std::vector<Point> result;

    auto itKnot1 = knots.begin();
    auto itKnot2 = std::next(itKnot1);
    auto itTgt1 = tangents.begin();
    auto itTgt2 = std::next(itTgt1);
    auto end = knots.end();
    for (; itKnot2 != end; ++itKnot1, ++itKnot2, ++itTgt1, ++itTgt2) {
        SplineSegment seg(*itKnot1, Point(itKnot1->x + itTgt1->x, itKnot1->y + itTgt1->y),
                          Point(itKnot2->x - itTgt2->x, itKnot2->y - itTgt2->y), *itKnot2);
        auto pts = seg.toPointSequence();
        std::move(pts.begin(), pts.end(), std::back_inserter(result));
    }
    result.emplace_back(knots.back());

    return result;
}
