/*
 * C interface to the Xournal++ document core, for the browser and for the native benchmark.
 * Lengths are page units (1/72 inch). Everything runs on one thread.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/// Opens a .xopp file from the (virtual) file system. Returns the page count, or -1. See core_error().
int core_open(const char* path);
const char* core_error(void);
double core_page_width(int page);
double core_page_height(int page);
int core_page_elements(int page);

/// Draws the part of a page that starts at pixel x, y into width * height RGBA pixels. Returns 0 on success.
int core_render(int page, double pixelsPerUnit, int x, int y, int width, int height, uint8_t* rgba);

/// Adds a pen stroke of count points (x, y, width each). recognize != 0 turns it into a clean shape if it looks like one.
int core_add_stroke(int page, const double* points, int count, uint32_t rgb, double width, int recognize);
void core_erase(int page, double x, double y, double halfSize, int wholeStrokes);
void core_erase_end(void);
int core_undo(void);
int core_redo(void);

/// Writes a .xopp file. Returns 0 on success.
int core_save(const char* path);

#ifdef __cplusplus
}
#endif
