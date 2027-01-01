#include "more.h"

#include <gtk-layer-shell.h>
#include <string.h>

#define CELL   32 /* one icon and the room around it, as on the bar */
#define SIDE   8  /* glass left and right of the icons */
#define BOTTOM 4  /* glass below them */

struct More {
  GtkWidget *top, *tray, *drop; /* NULL once they are gone */
  GtkWidget *dots, *label, *catcher;
  int bar_h;
  gboolean open, raised, sorting;
  double shown;   /* how far the glass hangs down now */
  double x, w, h; /* where it does, or did last */
  GtkGesture *press;
  guint sort_id, close_id;
  void (*changed)(void *);
  void *data;
};

int more_cols(int n) { return MAX(MIN(n, 5), (n + 1) / 2); }

/* ---------- the window ---------- */

static cairo_region_t *bar_region(More *m, int dx, int dy) {
  cairo_rectangle_int_t bar = {dx, dy, gtk_widget_get_allocated_width(m->top), m->bar_h};
  cairo_region_t *r = cairo_region_create_rectangle(&bar);
  if (m->raised) {
    cairo_rectangle_int_t hang = {dx + m->x, dy + m->bar_h, m->w, m->h};
    cairo_region_union_rectangle(r, &hang);
  }
  return r;
}

/* only the glass takes clicks; the see-through rest of the window doesn't */
static void set_clicks(More *m) {
  if (!m->top || !gtk_widget_get_realized(m->top)) return;
  cairo_region_t *bar = bar_region(m, 0, 0);
  gtk_widget_input_shape_combine_region(m->top, bar);
  cairo_region_destroy(bar);
  gtk_widget_queue_draw(m->top);
  if (!m->catcher || !gtk_widget_get_realized(m->catcher)) return;
  cairo_rectangle_int_t all = {0, 0, gtk_widget_get_allocated_width(m->catcher), gtk_widget_get_allocated_height(m->catcher)};
  cairo_region_t *rest = cairo_region_create_rectangle(&all);
  bar = bar_region(m, gtk_layer_get_margin(GTK_WINDOW(m->top), GTK_LAYER_SHELL_EDGE_LEFT),
                   gtk_layer_get_margin(GTK_WINDOW(m->top), GTK_LAYER_SHELL_EDGE_TOP));
  cairo_region_subtract(rest, bar);
  gtk_widget_input_shape_combine_region(m->catcher, rest);
  cairo_region_destroy(bar);
  cairo_region_destroy(rest);
}

static gboolean on_elsewhere(GtkWidget *w, GdkEvent *ev, gpointer data) {
  more_close(data);
  return TRUE;
}

static void on_catcher_size(GtkWidget *w, GtkAllocation *al, gpointer data) { set_clicks(data); }

/* an invisible window over everything else: a click on it closes the glass */
static void catcher_show(More *m) {
  if (m->catcher || !gtk_widget_get_realized(m->top)) return;
  GtkWidget *c = m->catcher = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  GdkVisual *see_through = gdk_screen_get_rgba_visual(gtk_widget_get_screen(c));
  if (see_through) gtk_widget_set_visual(c, see_through);
  gtk_widget_set_app_paintable(c, TRUE);
  GtkWindow *win = GTK_WINDOW(c);
  gtk_layer_init_for_window(win);
  gtk_layer_set_namespace(win, "waybar-more");
  gtk_layer_set_layer(win, GTK_LAYER_SHELL_LAYER_TOP);
  gtk_layer_set_monitor(win, gdk_display_get_monitor_at_window(gtk_widget_get_display(c), gtk_widget_get_window(m->top)));
  for (int edge = 0; edge < GTK_LAYER_SHELL_EDGE_ENTRY_NUMBER; edge++) gtk_layer_set_anchor(win, edge, TRUE);
  gtk_layer_set_exclusive_zone(win, -1);
  gtk_widget_add_events(c, GDK_BUTTON_PRESS_MASK);
  g_signal_connect(c, "button-press-event", G_CALLBACK(on_elsewhere), m);
  g_signal_connect(c, "size-allocate", G_CALLBACK(on_catcher_size), m);
  gtk_widget_show(c);
}

static void catcher_hide(More *m) { g_clear_pointer(&m->catcher, gtk_widget_destroy); }

/* the bar lives behind the windows; while the glass hangs down it's in front */
static void raise_bar(More *m, gboolean up) {
  if (!m->top || m->raised == up) return;
  m->raised = up;
  if (gtk_layer_is_layer_window(GTK_WINDOW(m->top)))
    gtk_layer_set_layer(GTK_WINDOW(m->top), up ? GTK_LAYER_SHELL_LAYER_TOP : GTK_LAYER_SHELL_LAYER_BOTTOM);
  set_clicks(m);
}

static void on_top_size(GtkWidget *w, GtkAllocation *al, gpointer data) { set_clicks(data); }

/* closed, and no glass left to wait for: back behind the windows */
static void lower_if_done(More *m) {
  if (!m->open && m->shown <= 0) raise_bar(m, FALSE);
}

/* ---------- the icons ---------- */

static GList *apps_in(GtkWidget *box) { /* the ones you can see */
  GList *all = gtk_container_get_children(GTK_CONTAINER(box)), *seen = NULL;
  for (GList *i = all; i; i = i->next)
    if (gtk_widget_get_visible(i->data)) seen = g_list_append(seen, i->data);
  g_list_free(all);
  return seen;
}

static void move_to(GtkWidget *app, GtkWidget *from, GtkWidget *to) {
  g_object_ref(app);
  gtk_container_remove(GTK_CONTAINER(from), app);
  if (GTK_IS_FIXED(to)) gtk_fixed_put(GTK_FIXED(to), app, 0, 0);
  else gtk_box_pack_start(GTK_BOX(to), app, TRUE, TRUE, 0); /* as Waybar does */
  g_object_unref(app);
}

/* put the icons in rows, and work out how big the glass around them is */
static int lay_out(More *m) {
  if (!m->drop) return 0;
  GList *apps = apps_in(m->drop);
  int n = g_list_length(apps), cols = more_cols(n), at = 0;
  for (GList *i = apps; i; i = i->next, at++) {
    GtkRequisition size;
    gtk_widget_get_preferred_size(i->data, NULL, &size);
    gtk_fixed_move(GTK_FIXED(m->drop), i->data, SIDE + at % cols * CELL + (CELL - size.width) / 2,
                   at / cols * CELL + (CELL - size.height) / 2);
  }
  g_list_free(apps);
  if (!n) return 0;
  m->w = cols * CELL + 2 * SIDE;
  m->h = (n + cols - 1) / cols * CELL + BOTTOM;

  GtkWidget *group = m->dots ? gtk_widget_get_parent(m->dots) : NULL;
  int mid = 0, left = 0, y;
  if (!group || !gtk_widget_translate_coordinates(m->dots, m->top, gtk_widget_get_allocated_width(m->dots) / 2, 0, &mid, &y) ||
      !gtk_widget_translate_coordinates(group, m->top, 0, 0, &left, &y))
    return n;
  double right = left + gtk_widget_get_allocated_width(group) - MORE_END - m->w;
  double x = MIN(mid - m->w / 2, right);
  m->x = (int)(x < left + MORE_END ? left : x); /* near the round end: straight down from it */
  gtk_widget_set_margin_start(m->drop, m->x);
  return n;
}

static gboolean on_app_event(GtkWidget *app, GdkEvent *ev, gpointer data);

static gboolean sort_now(gpointer data) {
  More *m = data;
  m->sort_id = 0;
  if (!m->tray || !m->drop) return G_SOURCE_REMOVE;
  m->sorting = TRUE;
  GList *bar = apps_in(m->tray), *below = apps_in(m->drop);
  int n = g_list_length(bar);
  for (GList *i = g_list_nth(bar, MORE_KEEP); i; i = i->next) move_to(i->data, m->tray, m->drop);
  for (GList *i = below; i && n < MORE_KEEP; i = i->next, n++) move_to(i->data, m->drop, m->tray);
  g_list_free(bar);
  g_list_free(below);
  m->sorting = FALSE;

  n = lay_out(m);
  gtk_widget_set_visible(m->dots, n > 0);
  if (!n) m->open = FALSE;
  if (!m->open) catcher_hide(m);
  lower_if_done(m);
  set_clicks(m);
  m->changed(m->data);
  return G_SOURCE_REMOVE;
}

/* Waybar is in the middle of something when it tells us: sort a moment later */
static void sort_soon(More *m) {
  if (!m->sorting && !m->sort_id) m->sort_id = g_idle_add_full(G_PRIORITY_HIGH_IDLE, sort_now, m, NULL);
}

static void on_visible(GObject *app, GParamSpec *what, gpointer data) { sort_soon(data); }

/* a new icon, perhaps (GTK has no signal for the way Waybar adds them) */
static void on_tray_size(GtkWidget *box, GtkAllocation *al, gpointer data) {
  More *m = data;
  GList *all = gtk_container_get_children(GTK_CONTAINER(box));
  for (GList *i = all; i; i = i->next) {
    if (g_object_get_data(i->data, "more") == m) continue;
    g_object_set_data(i->data, "more", m);
    g_signal_connect(i->data, "notify::visible", G_CALLBACK(on_visible), m);
    g_signal_connect(i->data, "event", G_CALLBACK(on_app_event), m);
    sort_soon(m);
  }
  g_list_free(all);
}

static void on_remove(GtkWidget *box, GtkWidget *app, gpointer data) { sort_soon(data); }

/* some apps open a menu instead; it hangs on the icon, so that has to stay */
static gboolean menu_is_up(More *m) {
  gboolean up = FALSE;
  GList *apps = m->drop ? apps_in(m->drop) : NULL;
  for (GList *i = apps; i; i = i->next)
    for (GList *menu = gtk_menu_get_for_attach_widget(i->data); menu; menu = menu->next)
      if (gtk_widget_get_mapped(menu->data)) up = TRUE;
  g_list_free(apps);
  return up;
}

static gboolean close_now(gpointer data) {
  More *m = data;
  m->close_id = 0;
  if (!menu_is_up(m)) more_close(m);
  return G_SOURCE_REMOVE;
}

static void close_soon(More *m) {
  if (m->open && !m->close_id) m->close_id = g_idle_add(close_now, m);
}

/* a click on the rest of the bar does what it always does, and closes the glass */
static void on_bar_press(GtkGesture *g, int n, double x, double y, gpointer data) {
  More *m = data;
  int dx = 0, dy;
  if (y >= m->bar_h || !m->dots || !gtk_widget_translate_coordinates(m->dots, m->top, 0, 0, &dx, &dy)) return;
  if (x < dx || x >= dx + gtk_widget_get_allocated_width(m->dots)) close_soon(m);
}

/* between the pills, where there is nothing to click */
static gboolean on_bare_press(GtkWidget *w, GdkEventButton *ev, gpointer data) {
  close_soon(data);
  return FALSE;
}

/* Waybar opens the app; afterwards the glass can go */
static gboolean on_app_event(GtkWidget *app, GdkEvent *ev, gpointer data) {
  More *m = data;
  if (ev->type == GDK_BUTTON_PRESS && ev->button.button == 1 && gtk_widget_get_parent(app) == m->drop)
    close_soon(m);
  return FALSE; /* not ours alone */
}

/* ---------- the dots ---------- */

static gboolean on_dots_click(GtkWidget *w, GdkEventButton *ev, gpointer data) {
  if (ev->type == GDK_BUTTON_PRESS && ev->button == 1) more_toggle(data);
  return TRUE;
}

static gboolean on_dots_hover(GtkWidget *w, GdkEventCrossing *ev, gpointer data) {
  More *m = data;
  if (ev->type == GDK_ENTER_NOTIFY) gtk_widget_set_state_flags(m->label, GTK_STATE_FLAG_PRELIGHT, FALSE);
  else gtk_widget_unset_state_flags(m->label, GTK_STATE_FLAG_PRELIGHT);
  return FALSE;
}

static void find_tray(GtkWidget *w, gpointer data) {
  GtkWidget **tray = data;
  if (*tray) return;
  if (GTK_IS_BOX(w) && !g_strcmp0(gtk_widget_get_name(w), "tray")) *tray = w;
  else if (GTK_IS_CONTAINER(w)) gtk_container_forall(GTK_CONTAINER(w), find_tray, data);
}

static void watch(GtkWidget **w) { g_object_add_weak_pointer(G_OBJECT(*w), (gpointer *)w); }
static void unwatch(GtkWidget **w) { if (*w) g_object_remove_weak_pointer(G_OBJECT(*w), (gpointer *)w); }

static void dots_new(More *m) {
  GtkWidget *module = gtk_widget_get_parent(m->tray), *group = gtk_widget_get_parent(module);
  m->dots = gtk_event_box_new();
  m->label = gtk_label_new("\U000f01d8");
  gtk_widget_set_name(m->label, "tray-more");
  gtk_container_add(GTK_CONTAINER(m->dots), m->label);
  gtk_widget_show(m->label);
  gtk_widget_add_events(m->dots, GDK_BUTTON_PRESS_MASK | GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
  g_signal_connect(m->dots, "button-press-event", G_CALLBACK(on_dots_click), m);
  g_signal_connect(m->dots, "enter-notify-event", G_CALLBACK(on_dots_hover), m);
  g_signal_connect(m->dots, "leave-notify-event", G_CALLBACK(on_dots_hover), m);
  watch(&m->dots);
  /* left of the tray; Waybar fills this side of the bar from the right */
  GtkPackType from;
  int place;
  gtk_container_child_get(GTK_CONTAINER(group), module, "pack-type", &from, "position", &place, NULL);
  if (from == GTK_PACK_END) gtk_box_pack_end(GTK_BOX(group), m->dots, FALSE, FALSE, 0);
  else gtk_box_pack_start(GTK_BOX(group), m->dots, FALSE, FALSE, 0);
  gtk_box_reorder_child(GTK_BOX(group), m->dots, place + (from == GTK_PACK_END));
}

/* make the bar's window taller, with the bar itself still at the top of it */
static void window_grow(More *m) {
  GtkWidget *bar = gtk_bin_get_child(GTK_BIN(m->top)), *both = gtk_overlay_new();
  g_object_ref(bar);
  gtk_container_remove(GTK_CONTAINER(m->top), bar);
  gtk_container_add(GTK_CONTAINER(both), bar);
  g_object_unref(bar);
  gtk_widget_set_valign(bar, GTK_ALIGN_START);
  gtk_widget_set_size_request(bar, -1, m->bar_h);
  m->drop = gtk_fixed_new();
  watch(&m->drop);
  gtk_widget_set_halign(m->drop, GTK_ALIGN_START);
  gtk_widget_set_valign(m->drop, GTK_ALIGN_START);
  gtk_widget_set_margin_top(m->drop, m->bar_h);
  gtk_overlay_add_overlay(GTK_OVERLAY(both), m->drop);
  gtk_container_add(GTK_CONTAINER(m->top), both);
  gtk_widget_show(both);
  if (gtk_layer_is_layer_window(GTK_WINDOW(m->top)))
    gtk_layer_set_exclusive_zone(GTK_WINDOW(m->top), m->bar_h); /* windows stay where they are */
  gtk_widget_set_size_request(m->top, -1, m->bar_h + MORE_ROOM);
}

/* ---------- for wsbubble.c ---------- */

More *more_new(GtkWidget *top, int bar_h, void (*changed)(void *), void *data) {
  More *m = g_new0(More, 1);
  m->top = top;
  m->bar_h = bar_h;
  m->changed = changed;
  m->data = data;
  watch(&m->top);
  find_tray(top, &m->tray);
  if (!m->tray) return m;
  watch(&m->tray);
  dots_new(m);
  window_grow(m);
  g_signal_connect(m->top, "size-allocate", G_CALLBACK(on_top_size), m);
  gtk_widget_add_events(m->top, GDK_BUTTON_PRESS_MASK);
  g_signal_connect(m->top, "button-press-event", G_CALLBACK(on_bare_press), m);
  m->press = gtk_gesture_multi_press_new(m->top);
  gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(m->press), 0); /* any */
  gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(m->press), GTK_PHASE_CAPTURE);
  g_signal_connect(m->press, "pressed", G_CALLBACK(on_bar_press), m);
  g_signal_connect(m->tray, "size-allocate", G_CALLBACK(on_tray_size), m);
  g_signal_connect(m->tray, "remove", G_CALLBACK(on_remove), m);
  g_signal_connect(m->drop, "remove", G_CALLBACK(on_remove), m);
  on_tray_size(m->tray, NULL, m);
  return m;
}

gboolean more_drop(More *m, double *x, double *w, double *h) {
  if (!m || !m->open || !m->drop) return FALSE;
  *x = m->x;
  *w = m->w;
  *h = m->h;
  return TRUE;
}

void more_progress(More *m, double h) {
  if (!m || !m->drop) return;
  /* the icons fade in once there is glass behind them */
  gtk_widget_set_opacity(m->drop, m->h > 0 ? CLAMP(2 * h / m->h - 1, 0, 1) : 0);
  gtk_widget_set_visible(m->drop, h > 0);
  m->shown = h;
  lower_if_done(m);
}

void more_toggle(More *m) {
  if (m->open) {
    more_close(m);
    return;
  }
  if (!m->top || !lay_out(m)) return;
  m->open = TRUE;
  raise_bar(m, TRUE);
  catcher_show(m);
  set_clicks(m);
  m->changed(m->data);
}

void more_close(More *m) {
  if (!m || !m->open) return;
  m->open = FALSE;
  catcher_hide(m);
  lower_if_done(m);
  m->changed(m->data);
}

void more_free(More *m) {
  if (!m) return;
  if (m->sort_id) g_source_remove(m->sort_id);
  if (m->close_id) g_source_remove(m->close_id);
  m->sorting = TRUE;
  catcher_hide(m);
  GtkWidget *boxes[] = {m->tray, m->drop};
  for (int b = 0; b < 2; b++) {
    if (!boxes[b]) continue;
    GList *all = gtk_container_get_children(GTK_CONTAINER(boxes[b]));
    for (GList *i = all; i; i = i->next) {
      g_signal_handlers_disconnect_by_data(i->data, m);
      g_object_set_data(i->data, "more", NULL);
      if (b && m->tray) move_to(i->data, m->drop, m->tray);
    }
    g_list_free(all);
    g_signal_handlers_disconnect_by_data(boxes[b], m);
  }
  if (m->press) g_signal_handlers_disconnect_by_data(m->press, m);
  g_clear_object(&m->press);
  if (m->top) g_signal_handlers_disconnect_by_data(m->top, m);
  if (m->dots) g_signal_handlers_disconnect_by_data(m->dots, m);
  unwatch(&m->top);
  unwatch(&m->tray);
  unwatch(&m->drop);
  if (m->dots) {
    unwatch(&m->dots);
    gtk_widget_destroy(m->dots);
  }
  g_free(m);
}
