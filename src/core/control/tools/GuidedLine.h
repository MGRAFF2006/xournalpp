/*
 * Xournal++
 *
 * What the pen draws along a setsquare or a compass
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <vector>  // for vector

#include "model/GeometryTool.h"  // for GeometryToolType
#include "model/Point.h"         // for Point
#include "util/Point.h"          // for Point

/**
 * Along the longest side of the setsquare, from its middle through the angle scale, around the compass, or along its
 * marked radius. Places are document coordinates. Knows neither the page nor the window.
 */
class GuidedLine {
public:
    /// Where the geometry tool is. The height is in cm, the rotation in radian
    struct Frame {
        GeometryToolType type;
        xoj::util::Point<double> origin;
        double rotation;
        double height;

        /// In cm, turned and moved with the geometry tool
        xoj::util::Point<double> toLocal(double x, double y) const;
        Point toPage(double x, double y) const;
        /// A border in cm enlarges the geometry tool, or shrinks it if negative
        bool contains(double x, double y, double border = 0.) const;
    };

    explicit GuidedLine(const Frame& frame): frame(frame) {}

    /// Returns false if the pen is not at a place that guides it
    bool start(double x, double y);
    void moveTo(double x, double y);
    /// With filled, a part of a circle includes its middle. Never empty after start()
    std::vector<Point> getPoints(bool filled) const;

private:
    enum Kind { EDGE, RAY, ARC, RADIUS };

    Frame frame;
    Kind kind = EDGE;
    /// Along the edge, the radius, or as angle on the arc
    double min = 0;
    double max = 0;
    double last = 0;
    Point end;  ///< Of a ray
    double angle = 0;
};
