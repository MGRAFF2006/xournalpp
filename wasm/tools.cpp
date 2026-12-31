#include "tools.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "control/tools/GuidedLine.h"
#include "control/tools/ShapePoints.h"
#include "control/tools/StrokeBuilder.h"
#include "control/tools/StrokeStabilizer.h"
#include "model/Snapping.h"

namespace {
class Line: public StrokeBuilder {
public:
    void drawSegmentTo(const Point& p) override { points.push_back(hasPressure ? p : Point(p.x, p.y)); }
    size_t getPointCount() const override { return points.size(); }
    Point getPoint(size_t index) const override { return points[index]; }
    double getWidth() const override { return width; }
    void setLastWidth(double w) override { change(points.size() - 1, w); }
    void setSecondToLastWidth(double w) override { change(points.size() - 2, w); }
    void thickenFirstPoint(double w) override { change(0, w); }
    void change(size_t index, double w) {
        points[index].z = w;
        changed = std::min(changed, index);
    }

    std::vector<Point> points;
    double width = 1;
    size_t changed = 0;
};

Line line;
std::unique_ptr<StrokeStabilizer::Base> stabilizer;
double zoom = 1;
std::vector<Point> knots, tangents;
std::optional<GuidedLine> guided;
static_assert(sizeof(Point) == 3 * sizeof(double));

StrokeStabilizer::Input input(double x, double y, double pressure, double time) {
    return {x * zoom, y * zoom, pressure, static_cast<uint32_t>(static_cast<uint64_t>(time))};
}
}  // namespace

void tools_line_begin(int smooth, double amount, int steady, double z, double width, double x, double y, double pressure,
                      double time) {
    using namespace StrokeStabilizer;
    Options options;
    options.averagingMethod = static_cast<AveragingMethod>(smooth);
    options.preprocessor = static_cast<Preprocessor>(steady);
    options.buffersize = static_cast<size_t>(std::max(1., amount));
    options.sigma = std::max(.01, amount);
    options.deadzoneRadius = 4;  // In CSS pixels. The desktop's 1.3 is hardly noticeable here
    zoom = z;
    line = {};
    line.width = width;
    line.hasPressure = pressure >= 0;
    line.points.emplace_back(x, y, line.hasPressure ? pressure * width : Point::NO_PRESSURE);
    stabilizer = StrokeStabilizer::get(options);
    stabilizer->initialize(&line, zoom, input(x, y, pressure, time));
}

int tools_line_move(double x, double y, double pressure, double time) {
    line.changed = line.points.size();
    if (stabilizer) {
        stabilizer->processEvent(input(x, y, pressure, time));
    }
    return static_cast<int>(line.changed);
}

int tools_line_end() {
    line.changed = line.points.size();
    if (stabilizer) {
        stabilizer->finalizeStroke();
        stabilizer.reset();
    }
    return static_cast<int>(line.changed);
}

int tools_line_count() { return static_cast<int>(line.points.size()); }

const double* tools_line_points() { return reinterpret_cast<const double*>(line.points.data()); }

void tools_shape(int kind, double x1, double y1, double x2, double y2, double width, int equal, int centered) {
    const Point from(x1, y1), to = kind <= TOOLS_DOUBLE_ARROW ? Snapping::snapRotation({x2, y2}, from, .3) : Point(x2, y2);
    const double w = to.x - from.x, h = to.y - from.y;
    line = {};
    switch (kind) {
        case TOOLS_LINE:
            line.points = {from, to};
            break;
        case TOOLS_ARROW:
        case TOOLS_DOUBLE_ARROW:
            line.points = ShapePoints::arrow(from, to, width, kind == TOOLS_DOUBLE_ARROW).first;
            break;
        case TOOLS_RECTANGLE:
            line.points = ShapePoints::rectangle(from, w, h, equal, centered).first;
            break;
        case TOOLS_ELLIPSE:
            line.points = ShapePoints::ellipse(from, w, h, equal, centered).first;
            break;
        case TOOLS_AXES:
            line.points = ShapePoints::axes(from, w, h, equal, centered).first;
            break;
    }
}

void tools_curve_begin() {
    knots.clear();
    tangents.clear();
}

void tools_curve_knot(double x, double y, double tangentX, double tangentY) {
    knots.emplace_back(x, y);
    tangents.emplace_back(tangentX, tangentY);
}

void tools_curve_end() {
    line = {};
    if (!knots.empty()) {
        line.points = ShapePoints::curve(knots, tangents);
    }
}

int tools_guide_begin(int compass, double originX, double originY, double rotation, double height, double x, double y) {
    guided.emplace(GuidedLine::Frame{compass ? COMPASS : SETSQUARE, {originX, originY}, rotation, height});
    if (!guided->start(x, y)) {
        guided.reset();
        return 0;
    }
    tools_guide_move(x, y);
    return 1;
}

void tools_guide_move(double x, double y) {
    line = {};
    if (guided) {
        guided->moveTo(x, y);
        line.points = guided->getPoints(false);
    }
}
