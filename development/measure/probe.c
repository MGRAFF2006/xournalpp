// Loaded into Xournal++ (LD_PRELOAD). Scrolls, pinches and draws through GTK events and prints what the main thread needs.
#define _GNU_SOURCE
#include <gtk/gtk.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static GtkWidget *page; static GtkAdjustment *vadj; static int phase, step, armed, idle; static double c0, w0, last_paint, phase_end, ev_c, ev_w, cpu_end;
static double val[4][20000]; static int n; static double evmax, evs[20000]; static int en;
static double now(clockid_t c) { struct timespec t; clock_gettime(c, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static int cmp(const void* a, const void* b) { double x = *(double*)a, y = *(double*)b; return (x > y) - (x < y); }
static void stat3(const char* name, double* v, int k) { if (!k) return; qsort(v, k, 8, cmp); printf(" %s median %.1f p95 %.1f max %.1f |", name, v[k / 2], v[(int)(k * .95)], v[k - 1]); }
static double fv[20000], ft[20000]; static int fn;
static void report(const char* name) { if (fn && !strcmp(name, "scroll")) { int moved = 0; double gap = 0; for (int i = 1; i < fn; i++) { moved += fv[i] != fv[i - 1]; if (ft[i] - ft[i - 1] > gap) gap = ft[i] - ft[i - 1]; } printf("RESULT scroll detail: from %.0f to %.0f, %d painted positions in %.0f ms, longest gap %.0f ms\n", fv[0], gtk_adjustment_get_value(vadj), moved + 1, ft[fn - 1] - ft[0], gap); fn = 0; } printf("RESULT %-7s frames %3d |", name, n); stat3("cpu", val[0], n); stat3("wall", val[1], n); if (en) stat3("event", evs, en); printf("\n"); fflush(stdout); n = en = 0; }
static void before(GdkFrameClock* f, gpointer d) { c0 = now(CLOCK_THREAD_CPUTIME_ID); w0 = now(CLOCK_MONOTONIC); }
static void after(GdkFrameClock* f, gpointer d) { gdk_display_sync(gdk_display_get_default()); last_paint = now(CLOCK_MONOTONIC); if (armed && n < 20000) { val[0][n] = now(CLOCK_THREAD_CPUTIME_ID) - c0; val[1][n] = last_paint - w0; n++; if (fn > 19000) fn = 0; fv[fn] = gtk_adjustment_get_value(vadj); ft[fn++] = last_paint; } }
static void send(GdkEvent* e, GdkDevice* d) { gdk_event_set_device(e, d); gdk_event_set_source_device(e, d); double w = now(CLOCK_MONOTONIC); gtk_main_do_event(e); evs[en++] = now(CLOCK_MONOTONIC) - w; gdk_event_free(e); }
static double tall(void) { return gtk_widget_get_allocated_height(page) > gtk_adjustment_get_page_size(vadj) + 1 ? gtk_adjustment_get_value(vadj) : 0; } // 1.3.8 scrolls one tall widget
static GdkDevice* mouse(void) { return gdk_seat_get_pointer(gdk_display_get_default_seat(gdk_display_get_default())); }
static void pinch(int ph, double scale) { GdkEvent* e = gdk_event_new(GDK_TOUCHPAD_PINCH); GdkEventTouchpadPinch* p = &e->touchpad_pinch; p->window = g_object_ref(gtk_widget_get_window(page)); p->phase = ph; p->n_fingers = 2; p->scale = scale; p->x = 600; p->y = 400 + tall(); p->time = g_get_monotonic_time() / 1000; send(e, mouse()); }
static void pen(int type, double x, double y) { GdkEvent* e = gdk_event_new(type); GdkWindow* w = g_object_ref(gtk_widget_get_window(page)); guint32 t = g_get_monotonic_time() / 1000; int ox, oy; y += tall(); gdk_window_get_origin(w, &ox, &oy);
  if (type == GDK_MOTION_NOTIFY) { GdkEventMotion* m = &e->motion; m->window = w; m->x = x; m->y = y; m->x_root = x + ox; m->y_root = y + oy; m->time = t; m->state = GDK_BUTTON1_MASK; }
  else { GdkEventButton* b = &e->button; b->window = w; b->x = x; b->y = y; b->x_root = x + ox; b->y_root = y + oy; b->button = 1; b->time = t; b->state = type == GDK_BUTTON_RELEASE ? GDK_BUTTON1_MASK : 0; } send(e, mouse()); }
static double look_cost;
static void next(void) { phase++; step = 0; n = en = 0; phase_end = now(CLOCK_MONOTONIC); cpu_end = now(CLOCK_PROCESS_CPUTIME_ID) - look_cost; }
static double seen_change; static guint seen;
static void look(void) { // reads a strip in the middle of the view, to notice when what the user looks at changes
  double c = now(CLOCK_PROCESS_CPUTIME_ID); GtkWidget *sw = gtk_widget_get_ancestor(page, GTK_TYPE_SCROLLED_WINDOW), *top = gtk_widget_get_toplevel(page); int W = gtk_widget_get_allocated_width(sw), H = gtk_widget_get_allocated_height(sw), x, y;
  gtk_widget_translate_coordinates(sw, top, W / 2 - 60, 40, &x, &y); GdkPixbuf* p = gdk_pixbuf_get_from_window(gtk_widget_get_window(top), x, y, 120, H - 80); if (!p) return;
  const guchar* d = gdk_pixbuf_read_pixels(p); guint h = 5381; int n = gdk_pixbuf_get_rowstride(p) * (H - 80); for (int i = 0; i < n; i += 3) h = h * 33 + d[i]; g_object_unref(p);
  if (h != seen) { seen = h; seen_change = now(CLOCK_MONOTONIC); } look_cost += now(CLOCK_PROCESS_CPUTIME_ID) - c; }
static void settle(const char* what) { look(); // waits until nothing is drawn any more
  double t = now(CLOCK_MONOTONIC); static double cpu; static double last_busy; double c = now(CLOCK_PROCESS_CPUTIME_ID) - look_cost;
  if (step++ == 0) { cpu = c; last_busy = t; } if (c - cpu > 2.5) last_busy = t; cpu = c;
  if (t - last_busy > 1200 || step > 3000) { printf("RESULT %-7s picture final after %.0f ms, all work done after %.0f ms, process cpu %.0f ms\n", what, seen_change > phase_end ? seen_change - phase_end : 0, last_busy - phase_end, c - cpu_end); fflush(stdout); next(); } }
static gboolean tick(gpointer d) {
  static double y0, px, py;
  switch (phase) {
    case 0: settle("open"); break;
    case 1: if (!armed) fn = 0; armed = 1; if (step == 0) y0 = gtk_adjustment_get_value(vadj); if (step < 150) gtk_adjustment_set_value(vadj, y0 + 45 * ++step); else { report("scroll"); next(); } break;
    case 2: settle("scrolled"); break;
    case 3: if (step == 0) { pinch(GDK_TOUCHPAD_GESTURE_PHASE_BEGIN, 1); } if (step < 60) { step++; pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 1 + step / 60.); } else { pinch(GDK_TOUCHPAD_GESTURE_PHASE_END, 2); report("zoom-in"); next(); } break;
    case 4: settle("sharp"); break;
    case 5: if (step == 0) { pinch(GDK_TOUCHPAD_GESTURE_PHASE_BEGIN, 1); } if (step < 60) { step++; pinch(GDK_TOUCHPAD_GESTURE_PHASE_UPDATE, 1 - step / 110.); } else { pinch(GDK_TOUCHPAD_GESTURE_PHASE_END, 1 - 60 / 110.); report("zoom-out"); next(); } break;
    case 6: settle("sharp"); break;
    case 7: { int W = gtk_widget_get_allocated_width(page); if (step == 0) { px = W / 2 - 150; py = 300; pen(GDK_BUTTON_PRESS, px, py); } if (step < 90) { for (int i = 0; i < 4; i++) { double t = step + i / 4.; pen(GDK_MOTION_NOTIFY, px + 3 * t, py + 60 * sin(t / 6)); } step++; } else { report("pen"); double w = now(CLOCK_MONOTONIC); en = 0; pen(GDK_BUTTON_RELEASE, px + 270, py); printf("RESULT pen-up  %.1f ms\n", now(CLOCK_MONOTONIC) - w); next(); } break; }
    case 8: settle("ink"); break;
    case 9: case 11: case 13: { double to = gtk_adjustment_get_value(vadj) + (phase == 13 ? -31 : 31) * gtk_adjustment_get_page_size(vadj); double top = gtk_adjustment_get_upper(vadj) - gtk_adjustment_get_page_size(vadj); gtk_adjustment_set_value(vadj, to > top ? top : to < 0 ? 0 : to); next(); break; }
    case 10: case 12: case 14: settle("jump"); break;
    default: { struct { long a, b; } m = {0}; FILE* f = fopen("/proc/self/statm", "r"); if (f) { if (fscanf(f, "%ld %ld", &m.a, &m.b)) {} fclose(f); } printf("RESULT memory %ld MB\nRESULT done\n", m.b * 4 / 1024); fflush(stdout); _exit(0); }
  }
  if (armed) gtk_widget_queue_draw_area(page, 0, 0, 0, 0);
  return G_SOURCE_CONTINUE; }
static void walk(GtkWidget* w, gpointer d) { if (d) { printf("RESULT %*s%s mapped %d\n", GPOINTER_TO_INT(d), "", G_OBJECT_TYPE_NAME(w), gtk_widget_get_mapped(w)); if (GTK_IS_LABEL(w)) printf("RESULT   text: %s\n", gtk_label_get_text(GTK_LABEL(w))); if (GTK_IS_CONTAINER(w) && GPOINTER_TO_INT(d) < 6) gtk_container_forall(GTK_CONTAINER(w), walk, GINT_TO_POINTER(GPOINTER_TO_INT(d) + 1)); return; } if (!strcmp(G_OBJECT_TYPE_NAME(w), "GtkXournal")) page = w; else if (GTK_IS_CONTAINER(w)) gtk_container_forall(GTK_CONTAINER(w), walk, 0); }
static gboolean find(gpointer d) {
  static int tries; GList* l = gtk_window_list_toplevels(); GtkWidget* win = 0; for (GList* i = l; i && !page; i = i->next) { walk(i->data, 0); if (page) win = i->data; } g_list_free(l);
  if (!page || !gtk_widget_get_mapped(page)) { page = 0; if (++tries > 600) { printf("RESULT no page widget\n"); for (GList* i = gtk_window_list_toplevels(); i; i = i->next) walk(i->data, GINT_TO_POINTER(1)); fflush(stdout); _exit(3); } return G_SOURCE_CONTINUE; }
  static int sized; if (!sized++) { gtk_window_unmaximize(GTK_WINDOW(win)); const char* z = getenv("XPP_SIZE"); int W = 1400, H = 860; if (z) sscanf(z, "%dx%d", &W, &H); gtk_window_resize(GTK_WINDOW(win), W, H); return G_SOURCE_CONTINUE; } if (sized++ < 10) return G_SOURCE_CONTINUE;
  vadj = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(gtk_widget_get_ancestor(page, GTK_TYPE_SCROLLED_WINDOW))); if (gtk_adjustment_get_upper(vadj) <= gtk_adjustment_get_page_size(vadj)) printf("RESULT this page fits the window, scrolling measures nothing\n"); int s = gtk_widget_get_scale_factor(page);
  printf("RESULT %s, page area %dx%d, scale %d\n", G_OBJECT_TYPE_NAME(gdk_display_get_default()), gtk_widget_get_allocated_width(page), gtk_widget_get_allocated_height(page), s); fflush(stdout);
  GdkFrameClock* f = gtk_widget_get_frame_clock(page); g_signal_connect(f, "before-paint", G_CALLBACK(before), 0); g_signal_connect_after(f, "after-paint", G_CALLBACK(after), 0);
  next(); phase = 0; g_timeout_add(16, tick, 0); return G_SOURCE_REMOVE; }
__attribute__((constructor)) static void start(void) { if (getenv("XPP_PROBE")) { unsetenv("LD_PRELOAD"); g_timeout_add(100, find, 0); } }
