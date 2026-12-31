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

/// Opens a .xopp or .xoj file, or a PDF to write on, from the (virtual) file system. Returns the page count, or -1.
/// See core_error().
int core_open(const char* path);
/// Path of the PDF that the open file refers to but that was not found, or an empty text
const char* core_missing_pdf(void);
/// Uses this PDF for the pages that have one. Returns 0 on success.
int core_set_pdf(const char* path);
const char* core_error(void);
int core_page_count(void);
/// Stays with a page when it moves
int core_page_id(int page);
/// Grows whenever pages were added, removed or moved, also by undo and redo
int core_pages_version(void);
/// An empty page in front of the page `at` (or at the end), which looks like the one before it
int core_page_add(int at);
int core_page_duplicate(int page);
/// The last page cannot be deleted. These four return 0 on success.
int core_page_delete(int page);
/// Moves a page so that it becomes the page `to`
int core_page_move(int page, int to);
double core_page_width(int page);
double core_page_height(int page);
int core_page_elements(int page);

/// Draws the part of a page that starts at pixel x, y into width * height RGBA pixels. Returns 0 on success.
int core_render(int page, double pixelsPerUnit, int x, int y, int width, int height, uint8_t* rgba);

/// How many threads may draw one page
void core_set_threads(int count);

/// What changed since the last call: one page and the area to draw again as x, y, width, height. Returns 0 if nothing.
/// Call until it returns 0.
int core_take_change(int* page, double* area);

enum core_tool { CORE_PEN = 0, CORE_HIGHLIGHTER = 1 };
/// Adds a stroke of count points (x, y, width each; width <= 0 for an even stroke).
/// recognize != 0 turns it into a clean shape if it looks like one.
int core_add_stroke(int page, const double* points, int count, uint32_t rgb, double width, int tool, int recognize);
/// Whether the last stroke became a clean shape
int core_recognized(void);
void core_erase(int page, double x, double y, double halfSize, int wholeStrokes);
void core_erase_end(void);
int core_undo(void);
int core_redo(void);
int core_can_undo(void);
int core_can_redo(void);

/// Selects what lies inside an outline (x, y each) or, with 2 points and box != 0, inside a rectangle. Returns how many.
int core_select(int page, const double* outline, int count, int box);
/// Selects the uppermost thing at a place, within reach. Returns how many: 1 or 0.
int core_select_at(int page, double x, double y, double reach);
int core_select_all(int page);
void core_select_none(void);
int core_selected(void);
/// The frame around the selection
int core_selection_area(double* area);
/// Whether there is only ink, which can be stretched
int core_selection_only_ink(void);
/// Takes the selection off the page while it is dragged. It is drawn with core_render_selection meanwhile.
void core_selection_lift(void);
int core_render_selection(double pixelsPerUnit, double x, double y, int width, int height, uint8_t* rgba);
/// A setsquare (0) or compass (1) of a height in cm, without its rotation. x and y are the pixel of the picture's corner,
/// seen from its origin
int core_render_guide(int compass, double size, double pixelsPerUnit, double x, double y, int width, int height, uint8_t* rgba);
/// Puts it back: x is turned into fx * x + dx, y into fy * y + dy, then everything by angle about its middle.
void core_selection_drop(double fx, double fy, double dx, double dy, double angle);
void core_selection_delete(void);
void core_selection_duplicate(double dx, double dy);
void core_selection_color(uint32_t rgb);

/// Edits the uppermost text at a place, or a new one there. Places in a text are byte offsets. While a text is edited,
/// core_render draws it as it is now, and core_save writes it so. Every other change of the document ends it first.
/// Returns 0 if that is not possible, 1 for an existing text, 2 for a new one, which takes the given looks.
int core_text_begin(int page, double x, double y, uint32_t rgb, const char* font, double size);
int core_text_page(void);
const char* core_text_content(void);
/// anchor is the other end of the selection
void core_text_set(const char* content, int cursor, int anchor);
void core_text_cursor(int cursor, int anchor);
int core_text_find(double x, double y);
/// The places one line above and below the cursor, or -1. Going there again and again keeps to one abscissa.
void core_text_lines(int* places);
/// Frame of the text and then the line that is the cursor, each as x, y, width, height
void core_text_areas(double* areas);
uint32_t core_text_color(void);
double core_text_size(void);
/// Whether it keeps to the ruling and margins of the page (1) and flows around drawings (2)
int core_text_flow(void);
void core_text_style(uint32_t rgb, double size, int flow);
void core_text_end(void);

/// Writes a .xopp file. A PDF or pictures behind the pages go next to it as path.bg.pdf and so on. Returns 0 on success.
int core_save(const char* path);
/// Writes one .xopp package with everything inside, which Xournal++ 1.3 and newer open. Without a PDF or pictures behind
/// the pages it is the usual .xopp file. Returns 0 on success.
int core_save_copy(const char* path);
/// Writes a PDF of all pages as they look, with everything behind them. Returns 0 on success.
int core_export_pdf(const char* path);

#ifdef __cplusplus
}
#endif
