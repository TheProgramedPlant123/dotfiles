/* wsbubble: Hyprland workspace numbers for Waybar with one "liquid glass"
 * bubble that slides to the active workspace (Apple tab-bar style).
 *
 * Built as a Waybar CFFI module (a plug-in that draws its own widget).
 * The bubble's two edges are springs: the edge in the direction of travel is
 * stiffer, so the bubble stretches a little while it moves. The whole bubble
 * also shrinks while it travels, then pops back with a small wobble.
 * During a three-finger swipe it follows your fingers instead, using the
 * position sent by the swipesync plug-in (~/.config/hypr/plugins/swipesync).
 * Without that plug-in it still slides, just after the swipe.
 *
 * Waybar config:
 *   "cffi/wsbubble": {
 *       "module_path": "/home/cristian/.config/waybar/wsbubble/wsbubble.so",
 *       "min-workspaces": 5      // always show at least 1..5
 *   }
 * Build: make -C ~/.config/waybar/wsbubble
 */
#include "waybar_cffi_module.h"

#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib/gstdio.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const size_t wbcffi_version = 2;

#define MAXWS 10

/* look */
#define SLOT_W   32.0   /* width of one number's slot */
#define PILL_W   30.0   /* width of the bubble at rest */
#define PILL_PAD  6.0   /* gap above/below the bubble inside the bar */
#define FONT_PX  13
#define MAGNIFY  1.35   /* how much the bubble magnifies the glass behind it */

/* springs: stiffness k, damping ratio z (below 1 = a little overshoot) */
#define K_FRONT 520.0
#define Z_FRONT 0.72
#define K_BACK  300.0
#define Z_BACK  0.80

/* the bubbly part: how small it gets on the way, and how it pops back */
#define SHRINK  0.68    /* size while travelling (1 = no shrinking) */
#define K_SIZE  480.0   /* higher = quicker pop */
#define Z_SIZE  0.36    /* lower = more wobble */

typedef struct {
  GtkWidget *area;
  int min_shown, shown;
  int active;
  int windows[MAXWS + 1];
  int urgent[MAXWS + 1];
  int hover; /* slot under the mouse, 1-based, 0 = none */

  /* bubble edges (px from the widget's left) and their speeds */
  double left, right, vleft, vright;
  double size, vsize; /* 1 = normal size */
  gboolean swiping;   /* fingers are on the trackpad, moving workspaces */
  gint64 swipe_us;
  double off_left, off_right, off_size; /* catching up at the start of a swipe */
  int moving_right;
  gboolean placed;
  guint tick_id;
  gint64 last_us;

  GCancellable *cancel;
  GSocketConnection *evconn;
  GDataInputStream *evin;
  guint refresh_id, reconnect_id;

  /* the bar's glass (see "the bar's glass" below) */
  cairo_surface_t *glass;
  GFileMonitor *watch;
  gboolean changing;   /* the wallpaper is being animated */
  double lens;         /* how strongly the bubble magnifies: 0..1 */
  guint lens_id;
  GtkWidget *top;
  gulong top_draw;
} WS;

/* ---------- talking to Hyprland ---------- */

static char *hypr_path(const char *name) {
  const char *rt = g_getenv("XDG_RUNTIME_DIR");
  const char *sig = g_getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (!rt || !sig) return NULL;
  return g_strdup_printf("%s/hypr/%s/%s", rt, sig, name);
}

static GSocketConnection *hypr_connect(const char *name) {
  char *path = hypr_path(name);
  if (!path) return NULL;
  GSocketClient *client = g_socket_client_new();
  GSocketAddress *addr = g_unix_socket_address_new(path);
  GSocketConnection *conn =
      g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
  g_object_unref(addr);
  g_object_unref(client);
  g_free(path);
  return conn;
}

/* send one command, return the whole reply (caller frees) */
static char *hypr_request(const char *cmd) {
  GSocketConnection *conn = hypr_connect(".socket.sock");
  if (!conn) return NULL;
  GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
  g_output_stream_write_all(out, cmd, strlen(cmd), NULL, NULL, NULL);
  g_socket_shutdown(g_socket_connection_get_socket(conn), FALSE, TRUE, NULL);
  GInputStream *in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
  GString *s = g_string_new(NULL);
  char buf[4096];
  gssize n;
  while ((n = g_input_stream_read(in, buf, sizeof buf, NULL, NULL)) > 0)
    g_string_append_len(s, buf, n);
  g_object_unref(conn);
  return g_string_free(s, FALSE);
}

/* ---------- state ---------- */

static double target_center(WS *ws) { return (ws->active - 0.5) * SLOT_W; }

static gboolean tick(GtkWidget *w, GdkFrameClock *clock, gpointer data);

static void start_anim(WS *ws) {
  if (!ws->placed) { /* first time: just put the bubble there */
    ws->left = target_center(ws) - PILL_W / 2;
    ws->right = target_center(ws) + PILL_W / 2;
    ws->vleft = ws->vright = ws->vsize = 0;
    ws->size = 1;
    ws->placed = TRUE;
  } else if (!ws->tick_id) {
    ws->last_us = 0;
    ws->tick_id = gtk_widget_add_tick_callback(ws->area, tick, ws, NULL);
  }
  ws->moving_right = target_center(ws) > (ws->left + ws->right) / 2;
  gtk_widget_queue_draw(ws->area);
}

static void set_active(WS *ws, int id) {
  if (id < 1 || id > MAXWS || id == ws->active) return;
  ws->swiping = FALSE;
  ws->active = id;
  ws->urgent[id] = 0;
  start_anim(ws);
}

static void set_shown(WS *ws, int shown) {
  if (shown > MAXWS) shown = MAXWS;
  if (shown == ws->shown) return;
  ws->shown = shown;
  gtk_widget_set_size_request(ws->area, (int)(shown * SLOT_W), -1);
}

/* the fingers have moved part of the way (0..1) from one workspace to another */
static void swipe_to(WS *ws, int from, int to, double part) {
  if (from < 1 || from > MAXWS || to < 1 || to > MAXWS || !ws->placed) return;
  part = CLAMP(part, 0, 1);
  gint64 now = g_get_monotonic_time();

  /* the front edge runs a little ahead and the back edge a little behind */
  double start = (from - 0.5) * SLOT_W, way = (to - from) * SLOT_W;
  double ahead = start + way * (1 - pow(1 - part, 1.5)), behind = start + way * pow(part, 1.5);
  double left = MIN(ahead, behind) - PILL_W / 2, right = MAX(ahead, behind) + PILL_W / 2;
  /* it shrinks early on and stays small until the fingers lift */
  double t = CLAMP(part / 0.4, 0, 1);
  double size = 1 - (1 - SHRINK) * t * t * (3 - 2 * t);

  double dt = 0;
  if (!ws->swiping) {
    ws->swiping = TRUE;
    if (ws->tick_id) gtk_widget_remove_tick_callback(ws->area, ws->tick_id);
    ws->tick_id = 0;
    if (to > ws->shown) set_shown(ws, to);
    /* it may still be moving from last time: catch up smoothly, don't jump */
    ws->off_left = ws->left - left;
    ws->off_right = ws->right - right;
    ws->off_size = ws->size - size;
  } else {
    dt = (now - ws->swipe_us) / 1e6;
    double keep = exp(-dt / 0.05);
    ws->off_left *= keep;
    ws->off_right *= keep;
    ws->off_size *= keep;
  }
  left += ws->off_left;
  right += ws->off_right;
  size += ws->off_size;
  if (dt > 0.004) { /* remember the speed, so letting go carries on from it */
    ws->vleft = CLAMP((left - ws->left) / dt, -900, 900);
    ws->vright = CLAMP((right - ws->right) / dt, -900, 900);
  }
  ws->vsize = 0;
  ws->left = left;
  ws->right = right;
  ws->size = size;
  ws->swipe_us = now;
  gtk_widget_queue_draw(ws->area);
}

static void refresh_state(WS *ws) {
  char *txt = hypr_request("workspaces");
  if (txt) {
    memset(ws->windows, 0, sizeof ws->windows);
    int cur = 0, highest = 0;
    for (char *line = strtok(txt, "\n"); line; line = strtok(NULL, "\n")) {
      int id, n;
      if (sscanf(line, "workspace ID %d", &id) == 1 ||
          sscanf(line, "workspace %d", &id) == 1) {
        cur = (id >= 1 && id <= MAXWS) ? id : 0;
        if (cur > highest) highest = cur;
      } else if (cur && sscanf(line, " windows: %d", &n) == 1) {
        ws->windows[cur] = n;
      }
    }
    g_free(txt);
    txt = hypr_request("activeworkspace");
    int act = 0;
    if (txt && sscanf(txt, "workspace ID %d", &act) != 1) sscanf(txt, "workspace %d", &act);
    g_free(txt);
    if (act > highest) highest = act;

    set_shown(ws, MAX(ws->min_shown, highest));
    set_active(ws, act);
  }
  gtk_widget_queue_draw(ws->area);
}

static gboolean refresh_idle(gpointer data) {
  WS *ws = data;
  ws->refresh_id = 0;
  refresh_state(ws);
  return G_SOURCE_REMOVE;
}

static void queue_refresh(WS *ws) {
  if (!ws->refresh_id) ws->refresh_id = g_timeout_add(30, refresh_idle, ws);
}

/* a window asked for attention: find its workspace */
static void mark_urgent(WS *ws, const char *addr) {
  char *txt = hypr_request("clients");
  if (!txt) return;
  char *key = g_strdup_printf("Window %s ", addr);
  char *p = strstr(txt, key);
  int id;
  if (p && (p = strstr(p, "workspace: ")) && sscanf(p, "workspace: %d", &id) == 1 &&
      id >= 1 && id <= MAXWS && id != ws->active) {
    ws->urgent[id] = 1;
    gtk_widget_queue_draw(ws->area);
  }
  g_free(key);
  g_free(txt);
}

static void handle_event(WS *ws, const char *line) {
  int id, to;
  char part[16];
  if (sscanf(line, "wsswipe>>%d,%d,%15s", &id, &to, part) == 3) {
    swipe_to(ws, id, to, g_ascii_strtod(part, NULL));
    return;
  } else if (g_str_has_prefix(line, "wsswipe>>end")) {
    if (ws->swiping) { /* let go without changing workspace: slide back */
      ws->swiping = FALSE;
      start_anim(ws);
    }
    return;
  }
  if (sscanf(line, "workspacev2>>%d,", &id) == 1) {
    set_active(ws, id); /* move right away, details follow in the refresh */
  } else if (g_str_has_prefix(line, "urgent>>")) {
    mark_urgent(ws, line + 8);
    return;
  } else if (!(g_str_has_prefix(line, "workspace") || g_str_has_prefix(line, "createworkspace") ||
               g_str_has_prefix(line, "destroyworkspace") || g_str_has_prefix(line, "openwindow") ||
               g_str_has_prefix(line, "closewindow") || g_str_has_prefix(line, "movewindow") ||
               g_str_has_prefix(line, "focusedmon"))) {
    return;
  }
  queue_refresh(ws);
}

static void connect_events(WS *ws);

static gboolean reconnect(gpointer data) {
  WS *ws = data;
  ws->reconnect_id = 0;
  connect_events(ws);
  return G_SOURCE_REMOVE;
}

static void on_line(GObject *src, GAsyncResult *res, gpointer data) {
  GError *err = NULL;
  char *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(src), res, NULL, &err);
  if (!line) {
    gboolean cancelled = err && g_error_matches(err, G_IO_ERROR, G_IO_ERROR_CANCELLED);
    g_clear_error(&err);
    if (cancelled) return; /* module is being removed; don't touch it */
    WS *ws = data;
    g_clear_object(&ws->evin);
    g_clear_object(&ws->evconn);
    ws->reconnect_id = g_timeout_add_seconds(2, reconnect, ws);
    return;
  }
  WS *ws = data;
  handle_event(ws, line);
  g_free(line);
  g_data_input_stream_read_line_async(ws->evin, G_PRIORITY_DEFAULT, ws->cancel, on_line, ws);
}

static void connect_events(WS *ws) {
  ws->evconn = hypr_connect(".socket2.sock");
  if (!ws->evconn) {
    ws->reconnect_id = g_timeout_add_seconds(2, reconnect, ws);
    return;
  }
  ws->evin = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(ws->evconn)));
  g_data_input_stream_read_line_async(ws->evin, G_PRIORITY_DEFAULT, ws->cancel, on_line, ws);
  queue_refresh(ws);
}

/* ---------- animation ---------- */

static void spring(double *x, double *v, double target, double k, double z, double dt) {
  double c = 2.0 * z * sqrt(k);
  double a = k * (target - *x) - c * *v;
  *v += a * dt;
  *x += *v * dt;
}

/* move everything forward by dt seconds; TRUE once it has come to rest */
static gboolean step(WS *ws, double dt) {
  double tl = target_center(ws) - PILL_W / 2, tr = target_center(ws) + PILL_W / 2;
  /* small fixed steps keep the springs stable at any frame rate */
  for (double t = 0; t < dt; t += 1.0 / 480) {
    double h = MIN(1.0 / 480, dt - t);
    if (ws->moving_right) {
      spring(&ws->right, &ws->vright, tr, K_FRONT, Z_FRONT, h);
      spring(&ws->left, &ws->vleft, tl, K_BACK, Z_BACK, h);
    } else {
      spring(&ws->left, &ws->vleft, tl, K_FRONT, Z_FRONT, h);
      spring(&ws->right, &ws->vright, tr, K_BACK, Z_BACK, h);
    }
    /* small while there is still a way to go, normal size on arrival */
    double away = fabs((ws->left + ws->right) / 2 - target_center(ws));
    spring(&ws->size, &ws->vsize, away > SLOT_W * 0.3 ? SHRINK : 1, K_SIZE, Z_SIZE, h);
  }

  if (fabs(ws->left - tl) < 0.05 && fabs(ws->right - tr) < 0.05 &&
      fabs(ws->vleft) < 0.5 && fabs(ws->vright) < 0.5 &&
      fabs(ws->size - 1) < 0.003 && fabs(ws->vsize) < 0.03) {
    ws->left = tl;
    ws->right = tr;
    ws->size = 1;
    ws->vleft = ws->vright = ws->vsize = 0;
    return TRUE;
  }
  return FALSE;
}

static gboolean tick(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
  WS *ws = data;
  gint64 now = gdk_frame_clock_get_frame_time(clock);
  double dt = ws->last_us ? (now - ws->last_us) / 1e6 : 1.0 / 60;
  ws->last_us = now;
  if (dt > 0.05) dt = 0.05;

  gboolean done = step(ws, dt);
  gtk_widget_queue_draw(w);
  if (!done) return G_SOURCE_CONTINUE;
  ws->tick_id = 0;
  return G_SOURCE_REMOVE;
}

/* ---------- drawing ---------- */

static void capsule(cairo_t *cr, double x, double y, double w, double h) {
  double r = MIN(h, w) / 2;
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - r, y + r, r, -G_PI / 2, 0);
  cairo_arc(cr, x + w - r, y + h - r, r, 0, G_PI / 2);
  cairo_arc(cr, x + r, y + h - r, r, G_PI / 2, G_PI);
  cairo_arc(cr, x + r, y + r, r, G_PI, 1.5 * G_PI);
  cairo_close_path(cr);
}

/* The bubble is a small clear lens: it shows the bar's own glass picture
 * (made by liquid.py) a little magnified, with light on its rim. No white fill. */
static void draw_bubble(cairo_t *cr, GtkWidget *w, WS *ws, double x, double y, double bw, double bh) {
  /* soft shadow underneath, so it floats */
  for (int i = 3; i >= 1; i--) {
    capsule(cr, x - i * 0.7, y + 1 - i * 0.5, bw + i * 1.4, bh + i * 1.4);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.07);
    cairo_fill(cr);
  }

  cairo_save(cr);
  capsule(cr, x, y, bw, bh);
  cairo_clip(cr);
  int ox = 0, oy = 0;
  gtk_widget_translate_coordinates(w, gtk_widget_get_toplevel(w), 0, 0, &ox, &oy);
  if (ws->glass && ws->lens > 0) {
    double cx = x + bw / 2, cy = y + bh / 2;
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, MAGNIFY, MAGNIFY);
    cairo_translate(cr, -cx, -cy);
    cairo_set_source_surface(cr, ws->glass, -ox, -oy);
    cairo_paint_with_alpha(cr, ws->lens);
  }
  cairo_restore(cr);

  cairo_save(cr);
  capsule(cr, x, y, bw, bh);
  cairo_clip(cr);
  /* light gathers at the bottom of a lens, and lifts its colors a touch */
  cairo_pattern_t *glow = cairo_pattern_create_linear(0, y, 0, y + bh);
  cairo_pattern_add_color_stop_rgba(glow, 0, 1, 1, 1, 0.06);
  cairo_pattern_add_color_stop_rgba(glow, 0.5, 1, 1, 1, 0.03);
  cairo_pattern_add_color_stop_rgba(glow, 1, 1, 1, 1, 0.16);
  cairo_set_source(cr, glow);
  cairo_paint(cr);
  cairo_pattern_destroy(glow);
  cairo_restore(cr);

  /* rim: bright at the upper left, again at the lower right */
  cairo_pattern_t *rim = cairo_pattern_create_linear(x + bw * 0.3, y, x + bw * 0.7, y + bh);
  cairo_pattern_add_color_stop_rgba(rim, 0, 1, 1, 1, 0.90);
  cairo_pattern_add_color_stop_rgba(rim, 0.45, 1, 1, 1, 0.16);
  cairo_pattern_add_color_stop_rgba(rim, 0.65, 1, 1, 1, 0.16);
  cairo_pattern_add_color_stop_rgba(rim, 1, 1, 1, 1, 0.60);
  cairo_set_line_width(cr, 1);
  capsule(cr, x + 0.5, y + 0.5, bw - 1, bh - 1);
  cairo_set_source(cr, rim);
  cairo_stroke(cr);
  cairo_pattern_destroy(rim);
}

static gboolean on_draw(GtkWidget *w, cairo_t *cr, gpointer data) {
  WS *ws = data;
  double H = gtk_widget_get_allocated_height(w);
  double ph = H - 2 * PILL_PAD;

  /* hover glow and urgent workspaces sit under the bubble */
  for (int i = 1; i <= ws->shown; i++) {
    double x = (i - 1) * SLOT_W + (SLOT_W - PILL_W) / 2;
    if (ws->urgent[i]) {
      capsule(cr, x, PILL_PAD, PILL_W, ph);
      cairo_set_source_rgba(cr, 1, 69 / 255.0, 58 / 255.0, 0.45);
      cairo_fill(cr);
    } else if (i == ws->hover && i != ws->active) {
      capsule(cr, x, PILL_PAD, PILL_W, ph);
      cairo_set_source_rgba(cr, 1, 1, 1, 0.10);
      cairo_fill(cr);
    }
  }

  /* the bubble: smaller and a little flatter on the way, then it pops back */
  double bw = ws->right - ws->left;
  double stretch = CLAMP((bw - PILL_W) / SLOT_W, 0, 1);
  double bh = MIN(ph * (1 - 0.14 * stretch) * ws->size, H - 2);
  double dw = bw * (1 + (ws->size - 1) * 0.6); /* width changes less than height */
  if (ws->active >= 1)
    draw_bubble(cr, w, ws, ws->left + (bw - dw) / 2, (H - bh) / 2, dw, bh);

  /* numbers: brighter where the bubble covers them */
  PangoLayout *layout = gtk_widget_create_pango_layout(w, NULL);
  PangoFontDescription *fd = pango_font_description_from_string("JetBrainsMono Nerd Font Bold");
  pango_font_description_set_absolute_size(fd, FONT_PX * PANGO_SCALE);
  pango_layout_set_font_description(layout, fd);
  for (int i = 1; i <= ws->shown; i++) {
    char num[4];
    snprintf(num, sizeof num, "%d", i);
    pango_layout_set_text(layout, num, -1);
    int tw, th;
    pango_layout_get_pixel_size(layout, &tw, &th);
    double cx = (i - 0.5) * SLOT_W;
    double cover = CLAMP((MIN(ws->right, cx + 6) - MAX(ws->left, cx - 6)) / 12.0, 0, 1);
    double base = ws->windows[i] ? 0.65 : 0.30;
    if (ws->urgent[i] || i == ws->hover) base = 1.0;
    double a = base + (1 - base) * cover;
    double tx = cx - tw / 2.0, ty = (H - th) / 2.0;
    cairo_move_to(cr, tx, ty + 1); /* faint shadow keeps it readable */
    cairo_set_source_rgba(cr, 0, 0, 0, 0.45 * a);
    pango_cairo_show_layout(cr, layout);
    cairo_move_to(cr, tx, ty);
    cairo_set_source_rgba(cr, 1, 1, 1, a);
    pango_cairo_show_layout(cr, layout);
  }
  pango_font_description_free(fd);
  g_object_unref(layout);
  return FALSE;
}

/* ---------- the bar's glass ----------
 * liquid.py makes the glass as a picture (~/.cache/liquid/bar.png), and this
 * paints it behind the whole bar. The same glass is also painted into the
 * wallpaper. So while wallpaper-picker.sh changes the wallpaper (the file
 * "changing" exists) the bar paints nothing, and the wallpaper's animation
 * shows through it. */

static char *glass_path(const char *name) {
  return g_build_filename(g_get_user_cache_dir(), "liquid", name, NULL);
}

static void glass_load(WS *ws) {
  char *path = glass_path("bar.png");
  cairo_surface_t *s = cairo_image_surface_create_from_png(path);
  g_free(path);
  if (cairo_surface_status(s) != CAIRO_STATUS_SUCCESS) {
    cairo_surface_destroy(s);
    return; /* keep the old one */
  }
  if (ws->glass) cairo_surface_destroy(ws->glass);
  ws->glass = s;
}

static gboolean on_top_draw(GtkWidget *top, cairo_t *cr, gpointer data) {
  WS *ws = data;
  if (ws->glass && !ws->changing) {
    cairo_save(cr);
    cairo_set_source_surface(cr, ws->glass, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  return FALSE; /* carry on with the icons and text */
}

static gboolean lens_step(gpointer data) {
  WS *ws = data;
  ws->lens = CLAMP(ws->lens + (ws->changing ? -0.12 : 0.06), 0, 1);
  gtk_widget_queue_draw(ws->area);
  if (ws->lens > 0 && ws->lens < 1) return G_SOURCE_CONTINUE;
  ws->lens_id = 0;
  return G_SOURCE_REMOVE;
}

static void on_glass_file(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  WS *ws = data;
  char *path = glass_path("changing");
  gboolean changing = g_file_test(path, G_FILE_TEST_EXISTS);
  g_free(path);
  if (changing == ws->changing) return;
  ws->changing = changing;
  if (!changing) glass_load(ws);
  if (!ws->lens_id) ws->lens_id = g_timeout_add(16, lens_step, ws);
  if (ws->top) gtk_widget_queue_draw(ws->top);
}

static void on_realize(GtkWidget *w, gpointer data) {
  WS *ws = data;
  if (ws->top) return;
  ws->top = gtk_widget_get_toplevel(w);
  g_object_add_weak_pointer(G_OBJECT(ws->top), (gpointer *)&ws->top);
  ws->top_draw = g_signal_connect(ws->top, "draw", G_CALLBACK(on_top_draw), ws);
  gtk_widget_queue_draw(ws->top);
}

static void glass_start(WS *ws) {
  char *path = glass_path("changing");
  g_unlink(path); /* left over from an interrupted change */
  g_free(path);
  glass_load(ws);
  ws->lens = 1;
  path = glass_path("");
  g_mkdir_with_parents(path, 0755);
  GFile *dir = g_file_new_for_path(path);
  g_free(path);
  ws->watch = g_file_monitor_directory(dir, G_FILE_MONITOR_NONE, NULL, NULL);
  g_object_unref(dir);
  if (ws->watch) {
    g_file_monitor_set_rate_limit(ws->watch, 0);
    g_signal_connect(ws->watch, "changed", G_CALLBACK(on_glass_file), ws);
  }
  g_signal_connect(ws->area, "realize", G_CALLBACK(on_realize), ws);
}

static void glass_stop(WS *ws) {
  if (ws->lens_id) g_source_remove(ws->lens_id);
  if (ws->watch) {
    g_signal_handlers_disconnect_by_data(ws->watch, ws);
    g_object_unref(ws->watch);
  }
  if (ws->top) {
    g_signal_handler_disconnect(ws->top, ws->top_draw);
    g_object_remove_weak_pointer(G_OBJECT(ws->top), (gpointer *)&ws->top);
  }
  if (ws->glass) cairo_surface_destroy(ws->glass);
}

/* ---------- mouse ---------- */

static int slot_at(WS *ws, double x) {
  int i = (int)(x / SLOT_W) + 1;
  return (i >= 1 && i <= ws->shown) ? i : 0;
}

static gboolean on_click(GtkWidget *w, GdkEventButton *ev, gpointer data) {
  WS *ws = data;
  int i = slot_at(ws, ev->x);
  if (ev->button != 1 || !i) return FALSE;
  char *cmd = g_strdup_printf("dispatch hl.dsp.focus({ workspace = %d })", i);
  g_free(hypr_request(cmd));
  g_free(cmd);
  return TRUE;
}

static gboolean on_motion(GtkWidget *w, GdkEventMotion *ev, gpointer data) {
  WS *ws = data;
  int i = slot_at(ws, ev->x);
  if (i != ws->hover) {
    ws->hover = i;
    gtk_widget_queue_draw(w);
  }
  return FALSE;
}

static gboolean on_enter(GtkWidget *w, GdkEventCrossing *ev, gpointer data) {
  GdkCursor *c = gdk_cursor_new_from_name(gtk_widget_get_display(w), "pointer");
  gdk_window_set_cursor(gtk_widget_get_window(w), c);
  if (c) g_object_unref(c);
  return FALSE;
}

static gboolean on_leave(GtkWidget *w, GdkEventCrossing *ev, gpointer data) {
  WS *ws = data;
  ws->hover = 0;
  gtk_widget_queue_draw(w);
  return FALSE;
}

/* ---------- Waybar plug-in entry points ---------- */

void *wbcffi_init(const wbcffi_init_info *info, const wbcffi_config_entry *cfg, size_t n) {
  WS *ws = g_new0(WS, 1);
  ws->min_shown = 5;
  for (size_t i = 0; i < n; i++)
    if (!strcmp(cfg[i].key, "min-workspaces")) ws->min_shown = CLAMP(atoi(cfg[i].value), 1, MAXWS);
  ws->shown = ws->min_shown;
  ws->cancel = g_cancellable_new();

  ws->area = gtk_drawing_area_new();
  gtk_widget_set_name(ws->area, "wsbubble");
  gtk_widget_set_size_request(ws->area, (int)(ws->shown * SLOT_W), -1);
  gtk_widget_set_margin_start(ws->area, 2);
  gtk_widget_set_margin_end(ws->area, 2);
  gtk_widget_add_events(ws->area, GDK_BUTTON_PRESS_MASK | GDK_POINTER_MOTION_MASK |
                                      GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
  g_signal_connect(ws->area, "draw", G_CALLBACK(on_draw), ws);
  g_signal_connect(ws->area, "button-press-event", G_CALLBACK(on_click), ws);
  g_signal_connect(ws->area, "motion-notify-event", G_CALLBACK(on_motion), ws);
  g_signal_connect(ws->area, "enter-notify-event", G_CALLBACK(on_enter), ws);
  g_signal_connect(ws->area, "leave-notify-event", G_CALLBACK(on_leave), ws);

  glass_start(ws);

  GtkContainer *root = info->get_root_widget(info->obj);
  gtk_container_add(root, ws->area);
  gtk_widget_show_all(GTK_WIDGET(root));

  refresh_state(ws);
  connect_events(ws);
  return ws;
}

void wbcffi_deinit(void *instance) {
  WS *ws = instance;
  g_cancellable_cancel(ws->cancel);
  if (ws->refresh_id) g_source_remove(ws->refresh_id);
  if (ws->reconnect_id) g_source_remove(ws->reconnect_id);
  if (ws->tick_id) gtk_widget_remove_tick_callback(ws->area, ws->tick_id);
  glass_stop(ws);
  g_clear_object(&ws->evin);
  g_clear_object(&ws->evconn);
  g_clear_object(&ws->cancel);
  g_free(ws);
}
