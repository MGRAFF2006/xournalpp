#include "StrokeBands.h"

#include <algorithm>  // for min
#include <atomic>     // for atomic
#include <cstddef>    // for ptrdiff_t, size_t
#include <thread>     // for thread
#include <vector>     // for vector

#include <cairo.h>  // for cairo_t, cairo_surface_t

#include "model/Stroke.h"             // for Stroke
#include "util/raii/CairoWrappers.h"  // for CairoSPtr

#include "StrokeView.h"  // for StrokeView
#include "View.h"        // for Context

namespace {
/// Below this, starting threads costs more than it saves
constexpr size_t MIN_STROKES = 200;
constexpr int MIN_BAND_ROWS = 32;

void drawVisible(std::span<const Stroke* const> strokes, const xoj::view::Context& ctx) {
    double minX, minY, maxX, maxY;
    cairo_clip_extents(ctx.cr, &minX, &minY, &maxX, &maxY);
    for (const Stroke* s: strokes) {
        // Square caps reach out of the bounding box
        const double w = s->getStrokeCapStyle() == StrokeCapStyle::SQUARE ? s->getWidth() : 0;
        if (s->intersectsArea(minX - w, minY - w, maxX - minX + 2 * w, maxY - minY + 2 * w)) {
            xoj::view::StrokeView(s).draw(ctx);
        }
    }
}
}  // namespace

void xoj::view::drawStrokesInBands(std::span<const Stroke* const> strokes, const Context& ctx,
                                   unsigned int threadCount) {
    cairo_surface_t* surface = cairo_get_target(ctx.cr);
    const bool plainImage = cairo_surface_get_type(surface) == CAIRO_SURFACE_TYPE_IMAGE &&
                            cairo_image_surface_get_format(surface) == CAIRO_FORMAT_ARGB32;
    const int rows = plainImage ? cairo_image_surface_get_height(surface) : 0;
    // More bands than threads, as ink is rarely spread evenly
    const int bands = std::min(2 * static_cast<int>(threadCount), rows / MIN_BAND_ROWS);
    if (threadCount < 2 || strokes.size() < MIN_STROKES || bands < 2) {
        drawVisible(strokes, ctx);
        return;
    }

    // Bounds are computed on first use, which must not happen in several threads at once
    for (const Stroke* s: strokes) {
        s->getBoundingBox();
    }

    cairo_surface_flush(surface);
    unsigned char* data = cairo_image_surface_get_data(surface);
    const int stride = cairo_image_surface_get_stride(surface);
    const int width = cairo_image_surface_get_width(surface);
    double scaleX, scaleY;
    cairo_surface_get_device_scale(surface, &scaleX, &scaleY);
    cairo_matrix_t matrix;
    cairo_get_matrix(ctx.cr, &matrix);

    std::atomic<int> nextBand = 0;
    auto work = [&]() {
        for (int band = nextBand++; band < bands; band = nextBand++) {
            const int from = static_cast<int>(static_cast<long long>(rows) * band / bands);
            const int to = static_cast<int>(static_cast<long long>(rows) * (band + 1) / bands);
            cairo_surface_t* part = cairo_image_surface_create_for_data(
                    data + static_cast<ptrdiff_t>(from) * stride, CAIRO_FORMAT_ARGB32, width, to - from, stride);
            cairo_surface_set_device_scale(part, scaleX, scaleY);
            xoj::util::CairoSPtr cr(cairo_create(part), xoj::util::adopt);
            cairo_surface_destroy(part);  // now owned by cr
            cairo_matrix_t shifted = matrix;
            shifted.y0 -= from / scaleY;
            cairo_set_matrix(cr.get(), &shifted);
            Context own = ctx;
            own.cr = cr.get();
            drawVisible(strokes, own);
        }
    };
    {
        std::vector<std::thread> helpers;
        helpers.reserve(threadCount - 1);
        for (unsigned int i = 1; i < threadCount; ++i) {
            helpers.emplace_back(work);
        }
        work();
        for (auto& h: helpers) {
            h.join();
        }
    }
    cairo_surface_mark_dirty(surface);
}
