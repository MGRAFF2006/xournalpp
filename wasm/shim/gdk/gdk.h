/*
 * Stand-in for GDK, holding just what the document core uses. No GTK is linked.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <cstdint>  // upstream relies on GTK bringing uint8_t along

#include <cairo.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <glib-object.h>

struct GdkRGBA {
    double red, green, blue, alpha;
};
using GdkRectangle = cairo_rectangle_int_t;

void gdk_cairo_set_source_rgba(cairo_t* cr, const GdkRGBA* rgba);
void gdk_cairo_set_source_pixbuf(cairo_t* cr, const GdkPixbuf* pixbuf, double x, double y);
guint gdk_threads_add_idle_full(gint priority, GSourceFunc function, gpointer data, GDestroyNotify notify);
