/*
 * Tools of Xournal++ that follow the pen without delay. The core works in the background and answers too late for that,
 * so the browser loads these as a small module of their own. One line at a time. Lengths are page units.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/// smooth: 0 off, 1 average over the last positions, 2 the same depending on speed. steady: 0 off, 1 dead zone, 2 inertia.
/// amount is the number of positions, or how strongly speed counts. pressure is a factor for width, or negative without.
void tools_line_begin(int smooth, double amount, int steady, double zoom, double width, double x, double y, double pressure, double time);
/// Returns the first point that is new or changed
int tools_line_move(double x, double y, double pressure, double time);
/// Goes to where the pen is
int tools_line_end(void);
int tools_line_count(void);
/// x, y and width of each point. Valid until the next call
const double* tools_line_points(void);

enum { TOOLS_LINE, TOOLS_ARROW, TOOLS_DOUBLE_ARROW, TOOLS_RECTANGLE, TOOLS_ELLIPSE, TOOLS_AXES };
/// A shape from one place to another as the current line. Lines and arrows snap to multiples of 15°. With equal, a
/// rectangle is a square and so on. With centered, the first place is its middle, or where the axes cross.
void tools_shape(int kind, double x1, double y1, double x2, double y2, double width, int equal, int centered);

/// A line along a setsquare (0) or a compass (1), whose height is in cm. The origin is the middle of the longest side, or
/// of the circle. Returns 0 if there is nothing to draw along at this place.
int tools_guide_begin(int compass, double originX, double originY, double rotation, double height, double x, double y);
void tools_guide_move(double x, double y);

/// A curve through places, each with the direction in which it goes on. begin forgets the one before.
void tools_curve_begin(void);
void tools_curve_knot(double x, double y, double tangentX, double tangentY);
void tools_curve_end(void);

#ifdef __cplusplus
}
#endif
