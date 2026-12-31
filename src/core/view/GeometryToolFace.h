/*
 * Xournal++
 *
 * The scales of setsquare and compass
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>  // for string

#include <cairo.h>  // for cairo_t

namespace xoj::view {

/// Draws a geometry tool of a certain height in cm, upright and with its origin at (0, 0). Knows nothing of a window.
class GeometryToolFace {
public:
    virtual ~GeometryToolFace() = default;
    /// In document units. Without what changes with the rotation
    virtual void draw(cairo_t* cr) const = 0;
    /// Shows the rotation (in radian) as a number. In cm
    virtual void drawRotation(cairo_t* cr, double rotation) const = 0;

    static constexpr double LINE_WIDTH_IN_CM = .02;

protected:
    static void showTextCenteredAndRotated(cairo_t* cr, const std::string& text, double angle);
};

class SetsquareFace: public GeometryToolFace {
public:
    explicit SetsquareFace(double height);
    void draw(cairo_t* cr) const override;
    void drawRotation(cairo_t* cr, double rotation) const override;

private:
    double height;

    /**
     * @brief the radius of the semi-circle for the angular marks
     */
    double radius = 4.5;

    /**
     * @brief the distance of the circle containing the rotation angle display from the mid point of the longest side of
     * the setsquare
     */
    double circlePos = 6.0;

    /**
     * @brief the distance (in cm) of the vertical marks from the symmetry axis of the setsquare
     */
    double horPosVmarks = 2.5;

    /**
     * @brief the index of the first vertical mark which should be drawn (which should not overlap with the measuring
     * marks)
     */
    int minVmark = 3;

    /**
     * @brief the index of the last vertical mark to be drawn
     */
    int maxVmark = 35;

    /**
     * @brief the number of angular marks that are left away on both ends (in order not to overlap with the measuring
     * marks)
     */
    int offset = 4;

    /**
     * @brief the index of the last horizontal mark to be drawn
     */
    int maxHmark = 70;

    void drawVerticalMarks(cairo_t* cr) const;
    void drawHorizontalMarks(cairo_t* cr) const;
    void drawAngularMarks(cairo_t* cr) const;
    void drawOutline(cairo_t* cr) const;
    void clipVerticalStripes(cairo_t* cr) const;
    void clipHorizontalStripes(cairo_t* cr) const;
};

class CompassFace: public GeometryToolFace {
public:
    explicit CompassFace(double height);
    void draw(cairo_t* cr) const override;
    void drawRotation(cairo_t* cr, double rotation) const override;

private:
    double height;

    /**
     * @brief the distance of the circle containing the rotation angle display from the center
     * of the compass
     */
    double circlePos = 2.;

    /**
     * @brief the distance of the angular captions (written numbers) for certain angles
     */
    double angularCaptionPos = .9;

    /**
     * @brief the index of the last horizontal mark to be drawn
     */
    int maxHmark = 30;

    /**
     * @brief after how many degrees should a new small angular mark be drawn
     */
    int angularOffset = 1;

    /**
     * @brief after how many degrees should a new big angular mark be drawn and a number be added
     */
    int angularCaptionOffset = 30;

    /**
     * @brief should the numbers along the measuring marks be drawn
     */
    bool drawRadialCaption = true;

    /**
     * @brief should the display of the rotation be drawn
     */
    bool drawRotationDisplay = true;

    void drawHorizontalMarks(cairo_t* cr) const;
    void drawAngularMarks(cairo_t* cr) const;
    void drawOutline(cairo_t* cr) const;
};
}  // namespace xoj::view
