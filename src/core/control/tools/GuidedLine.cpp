#include "GuidedLine.h"

#include <algorithm>  // for min, max
#include <cmath>      // for cos, sin, hypot, atan2, sqrt, remainder, abs, M_PI

#include "model/Setsquare.h"  // for Setsquare

/// How far from an edge the pen may be, in cm
constexpr double REACH = .5;

auto GuidedLine::Frame::toLocal(double x, double y) const -> xoj::util::Point<double> {
    const double dx = (x - origin.x) / CM, dy = (y - origin.y) / CM;
    const double c = std::cos(rotation), s = std::sin(rotation);
    return {c * dx + s * dy, -s * dx + c * dy};
}

auto GuidedLine::Frame::toPage(double x, double y) const -> Point {
    const double c = std::cos(rotation), s = std::sin(rotation);
    return {origin.x + CM * (c * x - s * y), origin.y + CM * (s * x + c * y)};
}

/// Distance from the shorter sides of a setsquare, positive outside. The nearer one counts
static double distanceFromLegs(const xoj::util::Point<double>& p, double height) {
    return (p.y + std::abs(p.x) - height) / std::sqrt(2.);
}

bool GuidedLine::Frame::contains(double x, double y, double border) const {
    const auto p = toLocal(x, y);
    if (type == COMPASS) {
        return std::hypot(p.x, p.y) <= height + border;
    }
    return -p.y < border && distanceFromLegs(p, height) < border;
}

bool GuidedLine::start(double x, double y) {
    if (!frame.contains(x, y)) {
        return false;
    }
    const auto p = frame.toLocal(x, y);
    if (frame.type == COMPASS) {
        const double distance = std::hypot(p.x, p.y);
        if (distance > frame.height - REACH) {
            kind = ARC;
            min = max = last = std::atan2(p.y, p.x);
        } else if (std::abs(p.y) <= REACH && p.x >= 0) {
            kind = RADIUS;
            min = max = distance;
        } else {
            return false;
        }
    } else if (p.y <= REACH) {
        kind = EDGE;
        min = max = p.x;
    } else if (distanceFromLegs(p, frame.height) >= -REACH) {
        kind = RAY;
        moveTo(x, y);
    } else {
        return false;
    }
    return true;
}

void GuidedLine::moveTo(double x, double y) {
    const auto p = frame.toLocal(x, y);
    double now = 0;
    switch (kind) {
        case RAY: {
            const double distance = std::hypot(p.x, p.y);
            if (distance >= Setsquare::radiusFromHeight(frame.height) || p.y < 0) {
                angle = std::atan2(p.y, p.x);
                end = Point(x, y);
            } else {
                // Within the scale, the angle stays
                end = frame.toPage(distance * std::cos(angle), distance * std::sin(angle));
            }
            return;
        }
        case EDGE:
            now = p.x;
            break;
        case RADIUS:
            now = std::hypot(p.x, p.y);
            break;
        case ARC:
            now = last + std::remainder(std::atan2(p.y, p.x) - last, 2 * M_PI);
            last = now;
            break;
    }
    min = std::min(min, now);
    max = std::max(max, now);
}

auto GuidedLine::getPoints(bool filled) const -> std::vector<Point> {
    switch (kind) {
        case RAY:
            return {frame.toPage(0, 0), end};
        case EDGE:
        case RADIUS:
            return {frame.toPage(min, 0), frame.toPage(max, 0)};
        case ARC:
            break;
    }
    constexpr int STEPS = 100;
    const double length = std::min(max - min, 2 * M_PI);
    const bool isSector = filled && max - min < 2 * M_PI;
    std::vector<Point> points;
    points.reserve(STEPS + 3);
    if (isSector) {
        points.push_back(frame.toPage(0, 0));
    }
    for (int i = 0; i <= STEPS; ++i) {
        const double a = min + length * i / STEPS;
        points.push_back(frame.toPage(frame.height * std::cos(a), frame.height * std::sin(a)));
    }
    if (isSector) {
        points.push_back(frame.toPage(0, 0));
    }
    return points;
}
