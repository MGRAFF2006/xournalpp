#include "tools.h"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

#include "control/tools/StrokeBuilder.h"
#include "control/tools/StrokeStabilizer.h"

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
