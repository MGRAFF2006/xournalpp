/*
 * Xournal++
 *
 * Draws many strokes with several threads
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <span>

class Stroke;

namespace xoj::view {
class Context;

/**
 * Draws the strokes in the given order, with the same result as drawing one after the other.
 *
 * The picture is cut into horizontal bands. Each thread draws all strokes that touch its band, and only writes to the
 * rows of that band. Falls back to a single thread if there is little to draw or the target is not a plain image.
 *
 * The context must not be clipped, and nobody may change the strokes meanwhile.
 */
void drawStrokesInBands(std::span<const Stroke* const> strokes, const Context& ctx, unsigned int threadCount);
}  // namespace xoj::view
