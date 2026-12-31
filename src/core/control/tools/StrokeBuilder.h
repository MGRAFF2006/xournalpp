/*
 * Xournal++
 *
 * A stroke while it is being drawn, as far as what computes its points needs it
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>  // for size_t

#include "model/Point.h"  // for Point

/// Knows neither the page nor the window, so that stabilizers work without them
class StrokeBuilder {
public:
    virtual ~StrokeBuilder() = default;

    /**
     * @brief Add a straight line to the stroke (if the movement is valid).
     * The line may be subdivided into smaller segments if the pressure variation is too big.
     * @param point The endpoint of the added line, with the pressure of the input device
     */
    void paintTo(Point point);

    /**
     * @brief Unconditionally add a segment to the stroke.
     * Warning: it does not set the width properly nor test if the motion is valid. Use paintTo instead.
     * @param point The endpoint of the added segment, with its width
     */
    virtual void drawSegmentTo(const Point& point) = 0;

    virtual size_t getPointCount() const = 0;
    virtual Point getPoint(size_t index) const = 0;
    virtual double getWidth() const = 0;
    virtual void setLastWidth(double width) = 0;
    virtual void setSecondToLastWidth(double width) = 0;
    /// The pen presses harder before it moves
    virtual void thickenFirstPoint(double width) = 0;

    /// Whether both device and tool are pressure sensitive
    bool hasPressure = false;

    /// Shorter movements are ignored
    static constexpr double PIXEL_MOTION_THRESHOLD = 0.3;
    static constexpr double MAX_WIDTH_VARIATION = 0.3;
};
