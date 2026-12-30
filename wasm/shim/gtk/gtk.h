/*
 * Stand-in for GTK, holding just what the document core uses. No GTK is linked.
 * The PDF outline lives in a GtkTreeModel upstream. It stays empty here.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <gdk/gdk.h>
#include <gio/gio.h>
#include <pango/pangocairo.h>

struct GtkWidget;
struct GtkWindow;
struct GtkComboBox;
struct GtkTreePath;
struct GtkTreeModel;
struct GtkTreeStore;
struct GtkTreeIter {
    int stamp;
    gpointer user_data, user_data2, user_data3;
};
struct GtkPaperSize;
using GtkAllocation = GdkRectangle;
enum GtkUnit { GTK_UNIT_NONE, GTK_UNIT_POINTS, GTK_UNIT_INCH, GTK_UNIT_MM };
using GtkTreeModelForeachFunc = gboolean (*)(GtkTreeModel*, GtkTreePath*, GtkTreeIter*, gpointer);

#define GTK_TREE_STORE(p) (reinterpret_cast<GtkTreeStore*>(p))
#define GTK_TREE_MODEL(p) (reinterpret_cast<GtkTreeModel*>(p))

inline GtkTreeStore* gtk_tree_store_new(int, ...) {
    return static_cast<GtkTreeStore*>(g_object_new(G_TYPE_OBJECT, nullptr));
}
inline void gtk_tree_store_append(GtkTreeStore*, GtkTreeIter*, GtkTreeIter*) {}
inline void gtk_tree_store_set(GtkTreeStore*, GtkTreeIter*, ...) {}
inline void gtk_tree_model_foreach(GtkTreeModel*, GtkTreeModelForeachFunc, gpointer) {}
inline gboolean gtk_tree_model_get_iter_first(GtkTreeModel*, GtkTreeIter*) { return FALSE; }
inline gboolean gtk_tree_model_iter_children(GtkTreeModel*, GtkTreeIter*, GtkTreeIter*) { return FALSE; }
inline gboolean gtk_tree_model_iter_next(GtkTreeModel*, GtkTreeIter*) { return FALSE; }
inline void gtk_tree_model_get(GtkTreeModel*, GtkTreeIter*, ...) {}
inline void gtk_widget_get_allocation(GtkWidget*, GtkAllocation* a) { *a = {0, 0, 0, 0}; }
