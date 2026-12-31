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

#ifdef __cplusplus
}
#endif
