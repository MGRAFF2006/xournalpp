#include <algorithm>
#include <cstdint>
#include <cstring>

#include <gdk/gdk.h>
#include <gio/gio.h>

void gdk_cairo_set_source_rgba(cairo_t* cr, const GdkRGBA* c) {
    cairo_set_source_rgba(cr, c->red, c->green, c->blue, c->alpha);
}

void gdk_cairo_set_source_pixbuf(cairo_t* cr, const GdkPixbuf* pixbuf, double x, double y) {
    const int width = gdk_pixbuf_get_width(pixbuf);
    const int height = gdk_pixbuf_get_height(pixbuf);
    const int channels = gdk_pixbuf_get_n_channels(pixbuf);
    const int sourceStride = gdk_pixbuf_get_rowstride(pixbuf);
    const guint8* source = gdk_pixbuf_read_pixels(pixbuf);
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    const int stride = cairo_image_surface_get_stride(surface);
    unsigned char* target = cairo_image_surface_get_data(surface);
    for (int row = 0; target && row < height; ++row) {
        const guint8* in = source + static_cast<ptrdiff_t>(row) * sourceStride;
        for (int col = 0; col < width; ++col, in += channels) {
            const uint32_t a = channels == 4 ? in[3] : 255;
            auto premultiplied = [a](uint32_t v) { return (v * a + 127) / 255; };
            const uint32_t pixel =
                    a << 24 | premultiplied(in[0]) << 16 | premultiplied(in[1]) << 8 | premultiplied(in[2]);
            std::memcpy(target + static_cast<ptrdiff_t>(row) * stride + static_cast<ptrdiff_t>(col) * 4, &pixel, 4);
        }
    }
    cairo_surface_mark_dirty(surface);
    cairo_set_source_surface(cr, surface, x, y);
    cairo_surface_destroy(surface);
}

guint gdk_threads_add_idle_full(gint priority, GSourceFunc function, gpointer data, GDestroyNotify notify) {
    return g_idle_add_full(priority, function, data, notify);
}

#ifdef __EMSCRIPTEN__
// GIO's application class mentions this function, which GLib leaves out here. Nothing in the core starts an application.
extern "C" GInputStream* g_unix_input_stream_new(gint, gboolean) { g_error("not available in a browser"); }
#endif
