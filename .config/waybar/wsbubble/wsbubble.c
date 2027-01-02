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
 *       "min-workspaces": 5,     // always show at least 1..5
 *       "bar-x": 12, "bar-y": 8  // the bar's margin-left and margin-top
 *   }
 * It also draws the bar's glass: one pill behind each of the left, middle and
 * right groups, stretching with a spring when a group needs more room. With
 * many apps open, the right one also stretches down (more.c).
 * Build: make -C ~/.config/waybar/wsbubble
 */
#include "waybar_cffi_module.h"

#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib-unix.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include "../../hypr/wallswipe/strip.h"
#include "more.h"
#include "shape.h"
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

typedef struct Lens Lens;

/* one glass pill: its edges (px in the bar) and their speeds */
typedef struct {
  GtkWidget *box;
  double left, right, vleft, vright;
  gboolean placed;
  Lens *lens;
} Pill;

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
  GFileMonitor *watch, *wall_watch;
  Pill pill[3];
  float *back;               /* the wallpaper behind the bar, prepared, RGB */
  int back_w, back_h;
  int bar_x, bar_y;          /* where the bar sits on the screen */
  guint pill_tick;
  gint64 pill_us;
  gboolean changing;   /* the wallpaper is being animated */
  /* only while the new wallpaper's circle is growing (see grow_start) */
  float *old_back, *new_back;
  guint grow_tick;
  gint64 grow_us;
  double grow_x, grow_y, grow_end, grow_secs;
  GCancellable *loading;     /* a wallpaper is being read in the background */
  gboolean grown;            /* the circle for this change already ran */
  /* only while wallswipe's ASCII band is on screen (see swipe_glass) */
  Strip *strip;
  gsize strip_size;
  guint strip_tick;
  int strip_seq;
  gint64 strip_new_us, strip_done_us;
  /* a live wallpaper (see live_glass) */
  Strip *live;
  gsize live_size;
  int live_fd;
  guint live_id, live_end;
  gint64 live_us;
  gboolean live_on;          /* the glass shows one of its pictures */
  guchar *seen;              /* a copy of the last one drawn */
  gsize seen_bytes;          /* how much of it the next one is held against; 0 = draw */
  double seen_key[17];       /* where the pills were then */
  GtkWidget *top;
  gulong top_draw;
  /* the part of the right pill that hangs down (see more.h) */
  More *more;
  guint more_id;
  int bar_h;                 /* the bar; the window is taller */
  double drop_x, drop_w, drop_h, vdrop_w, vdrop_h;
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
  more_close(ws->more);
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
  if (ws->glass) {
    double cx = x + bw / 2, cy = y + bh / 2;
    cairo_translate(cr, cx, cy);
    cairo_scale(cr, MAGNIFY, MAGNIFY);
    cairo_translate(cr, -cx, -cy);
    cairo_set_source_surface(cr, ws->glass, -ox, -oy);
    cairo_paint(cr);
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

  /* while the middle pill is still growing, stay inside it: new numbers
   * appear as the glass reaches them */
  Pill *mid = &ws->pill[1];
  int ax = 0, ay = 0;
  if (mid->placed && ws->top && gtk_widget_translate_coordinates(w, ws->top, 0, 0, &ax, &ay)) {
    cairo_rectangle(cr, mid->left - ax, -H, mid->right - mid->left, 3 * H);
    cairo_clip(cr);
  }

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
 * The wallpaper seen through thick clear glass: the middle is see-through, the
 * rounded edge bends the picture like a lens, and light catches the rim. It is
 * drawn here, live, so each pill can change its width. While
 * wallpaper-picker.sh changes the wallpaper, the new picture spreads through
 * the glass in the same growing circle as on the wallpaper itself. */

#define EDGE    13.0   /* how wide the rounded edge of the glass is */
#define BEND    26.0   /* how far the edge bends the picture */
#define FRINGE  0.10   /* tiny rainbow at the edge */
#define COLOR   1.18   /* colors a bit richer through the glass */
#define LIGHTEST 0.58  /* darkens the glass only where it is brighter than this */
#define RIM     0.85   /* strength of the light on the rim */
#define AA      2      /* samples per pixel each way, for smooth edges ... */
#define CALM    8.0    /* ... up to this far in; the picture hardly bends after that, and one will do */
#define K_PILL  260.0  /* growing spring: stiffness ... */
#define Z_PILL  0.68   /* ... and damping (below 1 = a little overshoot) */

static char *glass_path(const char *name) {
  return g_build_filename(g_get_user_cache_dir(), "liquid", name, NULL);
}

static char *wall_path(void) {
  return g_build_filename(g_get_home_dir(), "Pictures", "wallpaper.jpg", NULL);
}

/* average each value with its neighbours, r to each side, along one line */
static void blur_line(float *v, int n, int stride, int r, float *tmp) {
  for (int i = 0; i < n; i++) tmp[i] = v[i * stride];
  double sum = 0;
  for (int k = -r; k <= r; k++) sum += tmp[CLAMP(k, 0, n - 1)];
  for (int i = 0; i < n; i++) {
    v[i * stride] = sum / (2 * r + 1);
    sum += tmp[MIN(i + r + 1, n - 1)] - tmp[MAX(i - r, 0)];
  }
}

/* the same downwards, for all columns at once (much faster than one by one) */
static void blur_down(float *v, int n, int h, int r, float *tmp, float *sum) {
  memcpy(tmp, v, sizeof(float) * n * h);
  memset(sum, 0, sizeof(float) * n);
  for (int k = -r; k <= r; k++) {
    const float *row = tmp + (gsize)CLAMP(k, 0, h - 1) * n;
    for (int i = 0; i < n; i++) sum[i] += row[i];
  }
  float part = 1.0f / (2 * r + 1);
  for (int y = 0; y < h; y++) {
    const float *in = tmp + (gsize)MIN(y + r + 1, h - 1) * n, *out = tmp + (gsize)MAX(y - r, 0) * n;
    float *to = v + (gsize)y * n;
    for (int i = 0; i < n; i++) {
      to[i] = sum[i] * part;
      sum[i] += in[i] - out[i];
    }
  }
}

static void blur(float *v, int w, int h, int channels, int r, int passes) {
  float *tmp = g_new(float, (gsize)w * h * channels), *sum = g_new(float, w * channels);
  for (int p = 0; p < passes; p++) {
    for (int c = 0; c < channels; c++)
      for (int y = 0; y < h; y++) blur_line(v + (y * w) * channels + c, w, channels, r, tmp);
    blur_down(v, w * channels, h, r, tmp, sum);
  }
  g_free(sum);
  g_free(tmp);
}

static void grow_stop(WS *ws) {
  if (ws->grow_tick && ws->top) gtk_widget_remove_tick_callback(ws->top, ws->grow_tick);
  ws->grow_tick = 0;
  g_clear_pointer(&ws->old_back, g_free);
  g_clear_pointer(&ws->new_back, g_free);
}

/* tone a strip of wallpaper for glass; it becomes the picture behind the bar */
static void back_set(WS *ws, float *back, int w, int h) {
  float *light = g_new(float, w * h);
  blur(back, w, h, 3, 1, 1);
  for (int i = 0; i < w * h; i++)
    light[i] = .2126f * back[i * 3] + .7152f * back[i * 3 + 1] + .0722f * back[i * 3 + 2];
  float *gray = g_memdup2(light, sizeof(float) * w * h);
  blur(light, w, h, 1, 14, 3);
  for (int i = 0; i < w * h; i++) {
    float dim = MIN(1.0f, LIGHTEST / MAX(light[i], 0.001f));
    for (int c = 0; c < 3; c++)
      back[i * 3 + c] = CLAMP(gray[i] + (back[i * 3 + c] - gray[i]) * COLOR, 0, 1) * dim;
  }
  g_free(gray);
  g_free(light);
  ws->seen_bytes = 0; /* the next live picture is drawn, whatever it holds */
  g_free(ws->back);
  ws->back = back;
  ws->back_w = w;
  ws->back_h = h;
}

/* The same for one picture of a live wallpaper, but quick, as there are 30 a
 * second: only the rows y0..y1 and columns x0..x1 that glass covers, and the
 * brightness around each spot comes from blocks of CELL x CELL pixels (every
 * other row of them). px: back_w x back_h, RGBA. */
#define CELL 4
#define FAR  48 /* pixels: brightness from further away doesn't count */
static void back_live(WS *ws, const guchar *px, int x0, int x1, int y0, int y1) {
  int w = ws->back_w, h = ws->back_h;
  x0 = CLAMP(x0, 0, w), x1 = CLAMP(x1, x0, w), y0 = CLAMP(y0, 0, h), y1 = CLAMP(y1, y0, h);
  if (x0 == x1 || y0 == y1 || w < 2) return;
  int cx0 = MAX(0, x0 - FAR) / CELL, cx1 = (MIN(w, x1 + FAR) + CELL - 1) / CELL;
  int cw = cx1 - cx0, ch = (h + CELL - 1) / CELL;
  float *light = g_new(float, cw * ch);
  for (int cy = 0; cy < ch; cy++)
    for (int i = 0; i < cw; i++) {
      int from = (cx0 + i) * CELL, to = MIN(w, from + CELL), end = MIN(h, (cy + 1) * CELL), sum = 0, n = 0;
      for (int y = cy * CELL + (cy & 1); y < end; y += 2)
        for (int x = from; x < to; x++, n++) {
          const guchar *p = px + ((gsize)y * w + x) * 4;
          sum += 2126 * p[0] + 7152 * p[1] + 722 * p[2];
        }
      light[cy * cw + i] = n ? sum / (2550000.0f * n) : cy ? light[(cy - 1) * cw + i] : 0;
    }
  blur(light, cw, ch, 1, 3, 3); /* as wide as 14 pixels in back_set */

  int n = x1 - x0;
  float *line = g_new(float, n * 3 * 3), *dim = g_new(float, n);
  for (int y = y0 - 1; y <= y1; y++) { /* each spot averaged with its 8 neighbours */
    const guchar *p = px + ((gsize)CLAMP(y, 0, h - 1) * w + x0) * 4;
    float *to = line + (y + 3) % 3 * n * 3;
    int first = x0 == 0, last = n - (x1 == w);
    for (int x = first; x < last; x++)
      for (int c = 0; c < 3; c++) to[x * 3 + c] = p[x * 4 - 4 + c] + p[x * 4 + c] + p[x * 4 + 4 + c];
    for (int c = 0; c < 3; c++) { /* at the edge of the screen it counts double */
      if (first) to[c] = 2 * p[c] + p[(n > 1) * 4 + c];
      if (last < n) to[last * 3 + c] = 2 * p[last * 4 + c] + p[last * 4 - 4 + c];
    }
    int mid = y - 1; /* its three lines are there now */
    if (mid < y0) continue;

    float v = CLAMP((mid + .5f) / CELL - .5f, 0, ch - 1);
    int cy = MIN((int)v, MAX(0, ch - 2)), down = ch > 1 ? cw : 0, right = cw > 1;
    float fv = v - cy;
    for (int x = 0; x < n; x++) {
      float u = CLAMP((x0 + x + .5f) / CELL - .5f - cx0, 0, cw - 1);
      int i = MIN((int)u, MAX(0, cw - 2));
      const float *l = light + cy * cw + i;
      float fu = u - i;
      float around = (l[0] * (1 - fu) + l[right] * fu) * (1 - fv) + (l[down] * (1 - fu) + l[down + right] * fu) * fv;
      dim[x] = MIN(1.0f, LIGHTEST / MAX(around, 0.001f));
    }
    const float *a = line, *b = a + n * 3, *d = b + n * 3;
    float *out = ws->back + ((gsize)mid * w + x0) * 3;
    for (int x = 0; x < n; x++) {
      float rgb[3];
      for (int c = 0; c < 3; c++) rgb[c] = (a[x * 3 + c] + b[x * 3 + c] + d[x * 3 + c]) * (1 / (9 * 255.0f));
      float gray = .2126f * rgb[0] + .7152f * rgb[1] + .0722f * rgb[2];
      for (int c = 0; c < 3; c++) out[x * 3 + c] = CLAMP(gray + (rgb[c] - gray) * (float)COLOR, 0, 1) * dim[x];
    }
  }
  g_free(dim);
  g_free(line);
  g_free(light);
}

static gboolean back_screen(WS *ws, GdkRectangle *scr) {
  GdkDisplay *d = gdk_display_get_default();
  GdkMonitor *mon = gdk_display_get_monitor(d, 0);
  if (ws->top && gtk_widget_get_window(ws->top))
    mon = gdk_display_get_monitor_at_window(d, gtk_widget_get_window(ws->top));
  if (!mon) return FALSE;
  gdk_monitor_get_geometry(mon, scr);
  return scr->width > 0 && scr->height > 0;
}

/* cut out the strip of wallpaper behind the bar (w x h); NULL = can't read it */
static float *back_read(GdkRectangle scr, int w, int h) {
  char *path = wall_path();
  GdkPixbuf *img = gdk_pixbuf_new_from_file(path, NULL);
  g_free(path);
  if (!img) return NULL;

  /* fill the screen the way the wallpaper program does: cover, centred */
  double iw = gdk_pixbuf_get_width(img), ih = gdk_pixbuf_get_height(img);
  double k = MAX(scr.width / iw, scr.height / ih);
  GdkPixbuf *strip = gdk_pixbuf_new(GDK_COLORSPACE_RGB, gdk_pixbuf_get_has_alpha(img), 8, w, h);
  gdk_pixbuf_scale(img, strip, 0, 0, w, h, (scr.width - iw * k) / 2,
                   (scr.height - ih * k) / 2, k, k, GDK_INTERP_BILINEAR);
  g_object_unref(img);

  float *back = g_new(float, w * h * 3);
  const guchar *px = gdk_pixbuf_get_pixels(strip);
  int row = gdk_pixbuf_get_rowstride(strip), n = gdk_pixbuf_get_n_channels(strip);
  for (int y = 0; y < h; y++)
    for (int x = 0; x < w; x++)
      for (int c = 0; c < 3; c++) back[(y * w + x) * 3 + c] = px[y * row + x * n + c] / 255.0f;
  g_object_unref(strip);
  return back;
}

/* 140 rows: as many as wallswipe shares (STRIP_ROWS) */
#define BACK_H(ws, scr) MIN((scr).height, (ws)->bar_y + 132)

/* read it now (the bar waits) */
static void back_load(WS *ws) {
  GdkRectangle scr;
  if (!back_screen(ws, &scr)) return;
  float *back = back_read(scr, scr.width, BACK_H(ws, scr));
  if (!back) return; /* keep the old one */
  grow_stop(ws);
  back_set(ws, back, scr.width, BACK_H(ws, scr));
}

/* How light goes through one spot of a pill: where each colour comes from in
 * the wallpaper, and the light on the rim. It only depends on the pill's shape,
 * so it is worked out once and kept until the pill changes its width. */
typedef struct {
  int at;                /* green's place in ws->back (its upper left neighbour) */
  gint16 red, blue;      /* and theirs, counted from there */
  guint8 fx[3], fy[3];   /* how far on to the next neighbour, in 256ths */
  float keep;            /* how much of it arrives */
} Ray; /* small, or a picture's worth of them doesn't fit in the processor's cache */

/* what a whole pixel gets, besides what comes from the wallpaper */
typedef struct {
  float shine;
  guint32 alpha;
} Spot;

struct Lens {
  Shape shape;
  int W, rows, from, to, back_w, back_h;
  int *first;  /* per pixel: its first ray (one extra at the end) */
  Spot *spot;  /* per pixel */
  Ray *ray;
};

static void lens_free(Lens *l) {
  if (!l) return;
  g_free(l->first);
  g_free(l->spot);
  g_free(l->ray);
  g_free(l);
}

/* one colour's light comes from x, y in the wallpaper; returns its place there */
static int ray_aim(WS *ws, Ray *q, int c, double x, double y) {
  int ix = CLAMP(x - 0.5, 0, ws->back_w - 1.01) * 256, iy = CLAMP(y - 0.5, 0, ws->back_h - 1.01) * 256;
  q->fx[c] = ix & 255;
  q->fy[c] = iy & 255;
  return ((iy >> 8) * ws->back_w + (ix >> 8)) * 3 + c;
}

static Lens *lens_new(WS *ws, int W, int H, const Shape *s) {
  Lens *l = g_new0(Lens, 1);
  int from = MAX(0, (int)floor(s->x0)), to = MAX(from, MIN(W, (int)ceil(s->x0 + s->width))), n = 0;
  int rows = MIN(H, (int)ceil(s->h + s->drop_h));
  l->shape = *s;
  l->W = W;
  l->rows = rows;
  l->from = from;
  l->to = to;
  l->back_w = ws->back_w;
  l->back_h = ws->back_h;
  l->first = g_new(int, (gsize)(to - from) * rows + 1);
  l->spot = g_new(Spot, (gsize)(to - from) * rows + 1);
  l->ray = g_new(Ray, (gsize)(to - from) * rows * AA * AA + 1);
  for (int y = 0, i = 0; y < rows; y++)
    for (int x = from; x < to; x++, i++) {
      l->first[i] = n;
      float cover = 0, light = 0;
      double mid = shape_in(s, x + .5, y + .5, NULL, NULL);
      if (mid < -2) { /* nothing but air */
        l->spot[i] = (Spot){0, 0};
        continue;
      }
      int aa = mid > CALM ? 1 : AA;
      float part = 1.0f / (aa * aa);
      for (int sy = 0; sy < aa; sy++)
        for (int sx = 0; sx < aa; sx++) {
          double px = x + (sx + .5) / aa, py = y + (sy + .5) / aa;
          double d = shape_in(s, px, py, NULL, NULL), nx, ny; /* inwards */
          double alpha = CLAMP(d * AA + .5, 0, 1);
          if (alpha <= 0) continue;
          Ray *q = &l->ray[n++];
          int at[3];
          cover += alpha * part;
          if (d >= EDGE) { /* flat glass: straight through, no light on it */
            for (int c = 0; c < 3; c++) at[c] = ray_aim(ws, q, c, ws->bar_x + px, ws->bar_y + py);
            q->at = at[1];
            q->red = at[0] - at[1];
            q->blue = at[2] - at[1];
            q->keep = alpha * part;
            continue;
          }
          shape_in(s, px, py, &nx, &ny);
          double t = CLAMP(1 - d / EDGE, 0, 1);
          double bend = BEND * (1 - sqrt(CLAMP(1 - t * t, 0, 1)));
          double shade = exp(-pow((d - 3.5) / 2.5, 2)) * (0.06 + 0.08 * CLAMP(ny, 0, 1));
          double facing = nx * -0.45 + ny * -0.89;
          double rim = CLAMP(1.25 - fabs(d - 0.7) / 0.8, 0, 1);
          if (rim > 0)
            rim *= pow(CLAMP(facing, 0, 1), 1.5) + 0.55 * pow(CLAMP(-facing, 0, 1), 2.5) + 0.10;
          double shine = CLAMP(rim * RIM, 0, 1);
          light += shine * alpha * part;
          for (int c = 0; c < 3; c++) {
            double amount = 1 + (c - 1) * FRINGE;
            at[c] = ray_aim(ws, q, c, ws->bar_x + px - nx * bend * amount, ws->bar_y + py - ny * bend * amount);
          }
          q->at = at[1];
          q->red = at[0] - at[1]; /* a few rows at most */
          q->blue = at[2] - at[1];
          q->keep = (1 - shade) * (1 - shine) * alpha * part;
        }
      l->spot[i] = (Spot){light * 255 + .5f, cover * 255 + .5f};
    }
  l->first[(gsize)(to - from) * rows] = n;
  return l;
}

/* one pill of glass into the bar-sized picture */
static void glass_pill(WS *ws, Lens **lens, unsigned char *out, int stride, int W, int H, const Shape *s) {
  Lens *l = *lens;
  if (!l || l->W != W || l->rows > H || l->shape.x0 != s->x0 || l->shape.width != s->width || l->shape.h != s->h ||
      l->shape.drop_x != s->drop_x || l->shape.drop_w != s->drop_w || l->shape.drop_h != s->drop_h ||
      l->back_w != ws->back_w || l->back_h != ws->back_h) {
    lens_free(l);
    l = *lens = lens_new(ws, W, H, s);
  }
  const float *back = ws->back;
  int below = ws->back_w * 3;
  for (int y = 0, i = 0; y < l->rows; y++) {
    guint32 *line = (guint32 *)(out + y * stride);
    for (int x = l->from; x < l->to; x++, i++) {
      guint32 a = l->spot[i].alpha;
      if (!a) continue;
      float sum[3] = {0, 0, 0};
      for (const Ray *q = l->ray + l->first[i], *end = l->ray + l->first[i + 1]; q < end; q++)
        for (int c = 0; c < 3; c++) {
          const float *p = back + q->at + (c == 0 ? q->red : c == 2 ? q->blue : 0);
          float fx = q->fx[c] * (1 / 256.0f), fy = q->fy[c] * (1 / 256.0f);
          float up = p[0] + (p[3] - p[0]) * fx, down = p[below] + (p[below + 3] - p[below]) * fx;
          sum[c] += (up + (down - up) * fy) * q->keep;
        }
      float shine = l->spot[i].shine;
      guint32 red = sum[0] * 255 + shine, green = sum[1] * 255 + shine, blue = sum[2] * 255 + shine;
      line[x] = a << 24 | MIN(red, a) << 16 | MIN(green, a) << 8 | MIN(blue, a);
    }
  }
}

/* the rows of the window with glass in them */
static int glass_rows(WS *ws) {
  int all = gtk_widget_get_allocated_height(ws->top);
  return ws->bar_h && ws->drop_h <= 0 ? MIN(ws->bar_h, all) : all;
}

/* redraw the whole bar's glass from where the pills are now */
static void glass_paint(WS *ws) {
  if (!ws->top || !ws->back) return;
  int W = gtk_widget_get_allocated_width(ws->top), H = glass_rows(ws), was = 0;
  if (W < 2 || H < 2) return;
  if (ws->glass) was = cairo_image_surface_get_height(ws->glass);
  if (!ws->glass || cairo_image_surface_get_width(ws->glass) != W ||
      cairo_image_surface_get_height(ws->glass) != H) {
    if (ws->glass) cairo_surface_destroy(ws->glass);
    ws->glass = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, W, H);
  }
  cairo_surface_flush(ws->glass);
  unsigned char *out = cairo_image_surface_get_data(ws->glass);
  int stride = cairo_image_surface_get_stride(ws->glass);
  memset(out, 0, (size_t)stride * H);
  for (int i = 0; i < 3; i++) {
    Pill *p = &ws->pill[i];
    if (!p->placed || p->right - p->left < 8) continue;
    Shape s = {p->left, p->right - p->left, ws->bar_h ? ws->bar_h : H, 0, 0, 0};
    if (i == 2 && ws->drop_h > 0) s.drop_x = ws->drop_x, s.drop_w = ws->drop_w, s.drop_h = ws->drop_h;
    if (s.drop_h > 0 && s.drop_x < s.x0 + MORE_END) s.drop_x = s.x0; /* also while the pill grows */
    glass_pill(ws, &p->lens, out, stride, W, H, &s);
  }
  cairo_surface_mark_dirty(ws->glass);
  gtk_widget_queue_draw_area(ws->top, 0, 0, W, MAX(H, was));
}

/* where a pill wants to be: exactly behind its group of modules */
static gboolean pill_target(WS *ws, Pill *p, double *l, double *r) {
  if (!p->box || !ws->top) return FALSE;
  GtkAllocation al;
  gtk_widget_get_allocation(p->box, &al);
  int x = 0, y = 0;
  if (al.width < 8 || !gtk_widget_translate_coordinates(p->box, ws->top, 0, 0, &x, &y)) {
    *l = *r = p->placed ? (p->left + p->right) / 2 : 0;
  } else {
    *l = x;
    *r = x + al.width;
  }
  return TRUE;
}

/* the part that hangs down; TRUE = it's where it should be */
static gboolean drop_step(WS *ws, double dt) {
  double x, w, h;
  gboolean open = more_drop(ws->more, &x, &w, &h);
  if (!open && ws->drop_h <= 0) return TRUE;
  if (open) {
    if (ws->drop_h <= 0) ws->drop_w = w; /* just opened */
  } else {
    x = ws->drop_x, w = ws->drop_w, h = 0;
  }
  ws->drop_x = x;
  for (double t = 0; t < dt; t += 1.0 / 480) {
    double part = MIN(1.0 / 480, dt - t);
    spring(&ws->drop_w, &ws->vdrop_w, w, K_PILL, Z_PILL, part);
    spring(&ws->drop_h, &ws->vdrop_h, h, K_PILL, Z_PILL, part);
  }
  gboolean done = open ? fabs(ws->drop_h - h) < 0.1 && fabs(ws->vdrop_h) < 1 && fabs(ws->drop_w - w) < 0.1 && fabs(ws->vdrop_w) < 1
                       : ws->drop_h < 0.5; /* gone: no bouncing into the bar */
  if (done) {
    ws->drop_w = w;
    ws->drop_h = h;
    ws->vdrop_w = ws->vdrop_h = 0;
  }
  more_progress(ws->more, ws->drop_h);
  return done;
}

static gboolean pills_step(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
  WS *ws = data;
  gint64 now = gdk_frame_clock_get_frame_time(clock);
  double dt = ws->pill_us ? (now - ws->pill_us) / 1e6 : 1.0 / 60;
  ws->pill_us = now;
  if (dt > 0.05) dt = 0.05;
  gboolean done = TRUE;
  for (int i = 0; i < 3; i++) {
    Pill *p = &ws->pill[i];
    double l, r;
    if (!pill_target(ws, p, &l, &r)) continue;
    for (double t = 0; t < dt; t += 1.0 / 480) {
      double h = MIN(1.0 / 480, dt - t);
      spring(&p->left, &p->vleft, l, K_PILL, Z_PILL, h);
      spring(&p->right, &p->vright, r, K_PILL, Z_PILL, h);
    }
    if (fabs(p->left - l) < 0.1 && fabs(p->right - r) < 0.1 && fabs(p->vleft) < 1 && fabs(p->vright) < 1) {
      p->left = l;
      p->right = r;
      p->vleft = p->vright = 0;
    } else {
      done = FALSE;
    }
  }
  if (!drop_step(ws, dt)) done = FALSE;
  glass_paint(ws);
  if (!done) return G_SOURCE_CONTINUE;
  ws->pill_tick = 0;
  return G_SOURCE_REMOVE;
}

/* a group of modules changed size: let its pill move there */
static void pills_retarget(WS *ws) {
  if (!ws->top) return;
  gboolean move = FALSE;
  for (int i = 0; i < 3; i++) {
    Pill *p = &ws->pill[i];
    double l, r;
    if (!pill_target(ws, p, &l, &r)) continue;
    if (!p->placed) {
      if (r - l < 8) continue;
      p->left = l;
      p->right = r;
      p->placed = TRUE;
      move = TRUE;
    } else if (fabs(p->left - l) > 0.1 || fabs(p->right - r) > 0.1) {
      move = TRUE;
    }
  }
  double x, w, h = 0;
  if (!more_drop(ws->more, &x, &w, &h)) h = 0;
  if (fabs(h - ws->drop_h) > 0.1 || (h > 0 && (fabs(w - ws->drop_w) > 0.1 || fabs(x - ws->drop_x) > 0.1))) move = TRUE;
  if (move && !ws->pill_tick) {
    ws->pill_us = 0;
    ws->pill_tick = gtk_widget_add_tick_callback(ws->top, pills_step, ws, NULL);
  }
}

static void on_box_size(GtkWidget *box, GtkAllocation *al, gpointer data) { pills_retarget(data); }

static void find_boxes(GtkWidget *w, gpointer data) {
  WS *ws = data;
  static const char *names[3] = {"modules-left", "modules-center", "modules-right"};
  GtkStyleContext *ctx = gtk_widget_get_style_context(w);
  for (int i = 0; i < 3; i++)
    if (!ws->pill[i].box && gtk_style_context_has_class(ctx, names[i])) {
      ws->pill[i].box = w;
      g_signal_connect(w, "size-allocate", G_CALLBACK(on_box_size), ws);
      return;
    }
  if (GTK_IS_CONTAINER(w)) gtk_container_forall(GTK_CONTAINER(w), find_boxes, ws);
}

static gboolean on_top_draw(GtkWidget *top, cairo_t *cr, gpointer data) {
  WS *ws = data;
  if (!ws->pill[0].box || !ws->pill[1].box || !ws->pill[2].box) {
    find_boxes(top, ws);
    pills_retarget(ws);
  }
  if (ws->glass) {
    cairo_save(cr);
    cairo_set_source_surface(cr, ws->glass, 0, 0);
    cairo_paint(cr);
    cairo_restore(cr);
  }
  return FALSE; /* carry on with the icons and text */
}

/* awww's speed curve (its default, cubic-bezier .54,0,.34,.99) */
static double ease(double t) {
  double lo = 0, hi = 1, u = t;
  for (int i = 0; i < 30; i++) {
    u = (lo + hi) / 2;
    double x = 3 * u * (1 - u) * (1 - u) * 0.54 + 3 * u * u * (1 - u) * 0.34 + u * u * u;
    if (x < t) lo = u; else hi = u;
  }
  return 3 * u * u * (1 - u) * 0.99 + u * u * u;
}

/* one frame: new wallpaper inside the circle, old one outside */
static gboolean grow_step(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
  WS *ws = data;
  double t = CLAMP((g_get_monotonic_time() - ws->grow_us) / 1e6 / ws->grow_secs, 0, 1);
  double r = ws->grow_end * ease(t);
  /* only the frames in which the circle's edge is behind the bar change it */
  double in_x = MAX(0, MAX(-ws->grow_x, ws->grow_x - ws->back_w)), in_y = MAX(0, ws->grow_y - ws->back_h);
  if (t < 1 && r + 1 < hypot(in_x, in_y)) return G_SOURCE_CONTINUE;
  if (r > hypot(MAX(ws->grow_x, ws->back_w - ws->grow_x), MAX(ws->grow_y, ws->back_h - ws->grow_y)) + 1) t = 1;
  for (int y = 0; y < ws->back_h; y++)
    for (int x = 0; x < ws->back_w; x++) {
      double in = t >= 1 ? 1 : CLAMP(r - hypot(x + .5 - ws->grow_x, y + .5 - ws->grow_y) + .5, 0, 1);
      int i = (y * ws->back_w + x) * 3;
      for (int c = 0; c < 3; c++)
        ws->back[i + c] = ws->old_back[i + c] + (ws->new_back[i + c] - ws->old_back[i + c]) * in;
    }
  glass_paint(ws);
  gtk_widget_queue_draw(ws->area);
  if (t < 1) return G_SOURCE_CONTINUE;
  ws->grow_tick = 0;
  grow_stop(ws);
  return G_SOURCE_REMOVE;
}

/* Reading a big wallpaper takes a second or more, so a thread does it and the
 * bar carries on. The newest request wins; the thread never touches WS. */
typedef struct {
  GdkRectangle scr;
  int w, h;
  float *back;
  gint64 began;
  double x, y, secs; /* the growing circle; secs 0 = just switch */
} Load;

static void load_free(gpointer data) {
  Load *l = data;
  g_free(l->back);
  g_free(l);
}

static void load_thread(GTask *task, gpointer src, gpointer data, GCancellable *cancel) {
  Load *l = data;
  l->back = back_read(l->scr, l->w, l->h);
  g_task_return_boolean(task, l->back != NULL);
}

static void load_done(GObject *src, GAsyncResult *res, gpointer data) {
  GError *err = NULL;
  gboolean ok = g_task_propagate_boolean(G_TASK(res), &err);
  if (err) { /* a newer one is on its way, or the module is gone: don't touch it */
    g_error_free(err);
    return;
  }
  WS *ws = data;
  Load *l = g_task_get_task_data(G_TASK(res));
  g_clear_object(&ws->loading);
  ws->live_on = FALSE;
  /* unreadable: keep the old one; or a swipe has changed the glass since */
  if (!ok || ws->strip_tick || ws->strip_done_us > l->began) return;

  float *old = ws->back && l->secs > 0 && ws->back_w == l->w && ws->back_h == l->h
                   ? g_memdup2(ws->back, sizeof(float) * l->w * l->h * 3) : NULL;
  grow_stop(ws);
  back_set(ws, g_steal_pointer(&l->back), l->w, l->h); /* the new wallpaper */
  if (!old || !ws->top) { /* no circle, or the screen changed: just switch */
    g_free(old);
    glass_paint(ws);
    gtk_widget_queue_draw(ws->area);
    return;
  }
  ws->new_back = ws->back;
  ws->old_back = old;
  ws->back = g_memdup2(old, sizeof(float) * l->w * l->h * 3);

  /* the same centre and final size as awww's "grow" */
  ws->grow_x = l->x;
  ws->grow_y = l->scr.height - l->y;
  double far_x = ws->grow_x < l->scr.width / 2.0 ? l->scr.width - 1 - ws->grow_x : ws->grow_x;
  double far_y = ws->grow_y < l->scr.height / 2.0 ? l->scr.height - 1 - ws->grow_y : ws->grow_y;
  ws->grow_end = hypot(far_x, far_y);
  ws->grow_secs = l->secs;
  ws->grow_us = l->began;
  ws->grown = TRUE;
  ws->grow_tick = gtk_widget_add_tick_callback(ws->top, grow_step, ws, NULL);
}

static void load_start(WS *ws, double x, double y, double secs) {
  Load *l = g_new0(Load, 1);
  l->began = g_get_monotonic_time();
  if (!back_screen(ws, &l->scr)) {
    g_free(l);
    return;
  }
  l->w = l->scr.width;
  l->h = BACK_H(ws, l->scr);
  l->x = x;
  l->y = y;
  l->secs = secs;
  if (ws->loading) g_cancellable_cancel(ws->loading);
  g_clear_object(&ws->loading);
  ws->loading = g_cancellable_new();
  GTask *task = g_task_new(NULL, ws->loading, load_done, ws);
  g_task_set_task_data(task, l, load_free);
  g_task_run_in_thread(task, load_thread);
  g_object_unref(task);
}

/* the wallpaper's circle has just started: x, y as given to awww
 * (pixels from the left and from the BOTTOM of the screen) */
static void grow_start(WS *ws, double x, double y, double secs) {
  if (!ws->top || !ws->back || secs <= 0) return;
  ws->grown = FALSE;
  load_start(ws, x, y, secs);
}

/* ---------- the ASCII wallpaper swipe ----------
 * ~/.config/hypr/wallswipe draws a band of ASCII over the wallpaper and shares
 * the top of the picture, so the glass shows the same band. */

static void strip_close(WS *ws) {
  if (ws->strip_tick && ws->top) gtk_widget_remove_tick_callback(ws->top, ws->strip_tick);
  ws->strip_tick = 0;
  if (ws->strip) munmap(ws->strip, ws->strip_size);
  ws->strip = NULL;
}

static gboolean strip_open(WS *ws) {
  strip_close(ws);
  char *path = g_build_filename(g_get_user_runtime_dir(), "wallswipe-strip", NULL);
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  g_free(path);
  struct stat st;
  if (fd < 0) return FALSE;
  if (!fstat(fd, &st) && st.st_size > (off_t)sizeof(Strip)) {
    void *at = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (at != MAP_FAILED) {
      ws->strip = at;
      ws->strip_size = st.st_size;
    }
  }
  close(fd);
  if (ws->strip && (ws->strip->magic != STRIP_MAGIC || (int)ws->strip->w != ws->back_w ||
                    (int)ws->strip->h < ws->back_h ||
                    STRIP_BYTES(ws->strip->w, ws->strip->h) > ws->strip_size))
    strip_close(ws); /* another screen */
  return ws->strip != NULL;
}

static gboolean swipe_glass(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
  WS *ws = data;
  gboolean active = g_atomic_int_get(&ws->strip->active); /* before seq: nothing is missed */
  int seq = g_atomic_int_get(&ws->strip->seq);
  if (seq != ws->strip_seq && seq) {
    ws->strip_seq = seq;
    ws->strip_new_us = g_get_monotonic_time();
    int n = ws->back_w * ws->back_h;
    const guchar *px = (const guchar *)(ws->strip + 1);
    float *back = g_new(float, n * 3);
    for (int i = 0; i < n; i++)
      for (int c = 0; c < 3; c++) back[i * 3 + c] = px[i * 4 + c] / 255.0f;
    back_set(ws, back, ws->back_w, ws->back_h);
    glass_paint(ws);
    gtk_widget_queue_draw(ws->area);
  }
  gboolean stuck = active && g_get_monotonic_time() - ws->strip_new_us > 10 * G_USEC_PER_SEC;
  if (active && !stuck) return G_SOURCE_CONTINUE;
  if (stuck || !seq) { /* wallswipe stopped halfway: show the real wallpaper */
    back_load(ws);
    glass_paint(ws);
  }
  ws->strip_tick = 0;
  ws->strip_done_us = g_get_monotonic_time();
  strip_close(ws);
  return G_SOURCE_REMOVE;
}

static void swipe_glass_start(WS *ws) {
  if (!ws->top || !ws->back || ws->strip_tick || !strip_open(ws)) return;
  grow_stop(ws);
  ws->live_on = FALSE;
  /* strip_seq stays from last time: until wallswipe draws, the strip still
   * holds the end of the last swipe, which may not be the wallpaper any more */
  ws->strip_new_us = g_get_monotonic_time();
  ws->strip_tick = gtk_widget_add_tick_callback(ws->top, swipe_glass, ws, NULL);
}

/* ---------- live wallpapers ----------
 * wallswipe's slide.c shares the top of every picture that a live wallpaper
 * puts on screen and pokes our socket, so the glass moves along. When nothing
 * moves, nothing comes in and this costs nothing. */

static gboolean live_open(WS *ws) {
  int w = ws->back_w, h = ws->back_h;
  for (int fresh = 0; fresh < 2; fresh++) {
    if (ws->live && ws->live->magic == STRIP_MAGIC && (int)ws->live->w == w && (int)ws->live->h >= h &&
        LIVE_BYTES(ws->live->w, ws->live->h) <= ws->live_size)
      return TRUE;
    if (fresh) break;
    /* the first time, or for another screen size: look at the file (again) */
    if (ws->live) munmap(ws->live, ws->live_size);
    ws->live = NULL;
    char *path = g_build_filename(g_get_user_runtime_dir(), "wallswipe-live", NULL);
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    g_free(path);
    struct stat st;
    if (fd < 0) return FALSE;
    if (!fstat(fd, &st) && st.st_size > (off_t)sizeof(Strip)) {
      void *at = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
      if (at != MAP_FAILED) {
        ws->live = at;
        ws->live_size = st.st_size;
      }
    }
    close(fd);
  }
  return FALSE;
}

/* no pictures for a while, and nothing else has changed the glass since: the
 * live wallpaper has gone, and its still or another picture is there now */
static gboolean live_over(gpointer data) {
  WS *ws = data;
  if (ws->live_on && g_get_monotonic_time() - ws->live_us < G_USEC_PER_SEC) return G_SOURCE_CONTINUE;
  ws->live_end = 0;
  if (ws->live_on && !ws->loading) load_start(ws, 0, 0, 0);
  ws->live_on = FALSE;
  return G_SOURCE_REMOVE;
}

static gboolean live_glass(gint fd, GIOCondition cond, gpointer data) {
  WS *ws = data;
  char c[8];
  while (recv(fd, c, sizeof c, MSG_DONTWAIT) >= 0) {} /* only the newest picture counts */
  /* the swipe and Super+W's circle bring their own */
  if (!ws->top || !ws->back || ws->strip_tick || ws->grow_tick || ws->changing || !live_open(ws))
    return G_SOURCE_CONTINUE;
  int seq = g_atomic_int_get(&ws->live->seq);
  const guchar *px = (const guchar *)(ws->live + 1) + (seq & 1) * (gsize)ws->live->w * ws->live->h * 4;
  int H = ws->bar_h ? ws->bar_h : gtk_widget_get_allocated_height(ws->top);
  int pad = 2 + MAX(0, (int)(BEND * (1 + FRINGE)) - H), y0 = ws->bar_y - pad, y1 = ws->bar_y + H + pad;
  /* Most pictures are the same behind the bar as the one before: skip those.
   * Nothing further down than 48 rows below the glass can change it. */
  int rows = CLAMP(y1 + 48 + (ws->drop_h > 0 ? (int)ws->drop_h + pad : 0), 0, ws->back_h);
  gsize bytes = (gsize)ws->back_w * rows * 4, all = (gsize)ws->back_w * ws->back_h * 4;
  Pill *q = ws->pill;
  double key[17] = {ws->bar_x, ws->bar_y, H, ws->drop_x, ws->drop_w, ws->drop_h,
                    gtk_widget_get_allocated_width(ws->top), glass_rows(ws),
                    q[0].placed, q[0].left, q[0].right, q[1].placed, q[1].left, q[1].right,
                    q[2].placed, q[2].left, q[2].right};
  if (!ws->live_on || ws->pill_tick || ws->seen_bytes != bytes || memcmp(key, ws->seen_key, sizeof key) ||
      memcmp(ws->seen, px, bytes)) {
    /* draw from a copy, so what is remembered is what was drawn */
    ws->seen = g_realloc(ws->seen, all);
    memcpy(ws->seen, px, all);
    if (ws->pill_tick) { /* they are on the move */
      back_live(ws, ws->seen, 0, ws->back_w, y0, ws->drop_h > 0 ? ws->back_h : y1);
    } else {
      for (int i = 0; i < 3; i++) {
        Pill *p = &ws->pill[i];
        if (p->placed) back_live(ws, ws->seen, ws->bar_x + p->left - 2, ws->bar_x + p->right + 3, y0, i == 2 && ws->drop_h > 0 ? y1 + (int)ws->drop_h + pad : y1);
      }
    }
    glass_paint(ws);
    memcpy(ws->seen_key, key, sizeof key);
    ws->seen_bytes = ws->pill_tick ? 0 : bytes; /* after moving, draw once more */
  }
  ws->live_on = TRUE;
  ws->live_us = g_get_monotonic_time();
  if (!ws->live_end) ws->live_end = g_timeout_add_seconds(1, live_over, ws);
  return G_SOURCE_CONTINUE;
}

static void live_start(WS *ws) {
  struct sockaddr_un at = {.sun_family = AF_UNIX};
  char *path = g_build_filename(g_get_user_runtime_dir(), "wallswipe-bar", NULL);
  gboolean fits = g_strlcpy(at.sun_path, path, sizeof at.sun_path) < sizeof at.sun_path;
  ws->live_fd = fits ? socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0) : -1;
  if (ws->live_fd >= 0) {
    g_unlink(path); /* from the last bar; ours stays behind too, a newer bar may have replaced it */
    if (!bind(ws->live_fd, (struct sockaddr *)&at, sizeof at))
      ws->live_id = g_unix_fd_add(ws->live_fd, G_IO_IN, live_glass, ws);
  }
  g_free(path);
}

static void live_stop(WS *ws) {
  if (ws->live_id) g_source_remove(ws->live_id);
  if (ws->live_end) g_source_remove(ws->live_end);
  if (ws->live_fd >= 0) close(ws->live_fd);
  if (ws->live) munmap(ws->live, ws->live_size);
}

static void on_glass_file(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  WS *ws = data;

  /* wallpaper-picker.sh writes "x y seconds" here as the circle starts */
  char *name = g_file_get_basename(f);
  gboolean is_grow = g_str_equal(name, "grow"), is_swipe = g_str_equal(name, "swipe");
  g_free(name);
  if (is_swipe) {
    if (ev != G_FILE_MONITOR_EVENT_DELETED) swipe_glass_start(ws);
    return;
  }
  if (is_grow) {
    char *path = glass_path("grow"), *text = NULL;
    double x, y, secs;
    if (ev == G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT && g_file_get_contents(path, &text, NULL, NULL) &&
        sscanf(text, "%lf %lf %lf", &x, &y, &secs) == 3)
      grow_start(ws, x, y, secs);
    g_free(text);
    g_free(path);
    return;
  }

  char *path = glass_path("changing");
  gboolean changing = g_file_test(path, G_FILE_TEST_EXISTS);
  g_free(path);
  if (changing == ws->changing) return;
  ws->changing = changing;
  if (changing) ws->grown = FALSE;
  /* keep the old glass / the circle brings the new one / it is being read */
  if (changing || ws->grown || ws->loading) return;
  load_start(ws, 0, 0, 0);
}

static void on_wall_file(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  WS *ws = data;
  if (ws->changing || ev != G_FILE_MONITOR_EVENT_CHANGES_DONE_HINT) return;
  /* a swipe saved this one; the glass has it already */
  if (ws->strip_tick || g_get_monotonic_time() - ws->strip_done_us < G_USEC_PER_SEC) return;
  load_start(ws, 0, 0, 0);
}

static void on_more(void *data) { pills_retarget(data); }

/* not while the window is still being put together */
static gboolean more_start(gpointer data) {
  WS *ws = data;
  if (ws->top && gtk_widget_get_allocated_height(ws->top) < 2) return G_SOURCE_CONTINUE;
  ws->more_id = 0;
  if (!ws->top) return G_SOURCE_REMOVE;
  ws->bar_h = gtk_widget_get_allocated_height(ws->top);
  ws->more = more_new(ws->top, ws->bar_h, on_more, ws);
  return G_SOURCE_REMOVE;
}

static void on_realize(GtkWidget *w, gpointer data) {
  WS *ws = data;
  if (ws->top) return;
  ws->top = gtk_widget_get_toplevel(w);
  g_object_add_weak_pointer(G_OBJECT(ws->top), (gpointer *)&ws->top);
  ws->top_draw = g_signal_connect(ws->top, "draw", G_CALLBACK(on_top_draw), ws);
  back_load(ws);
  if (strip_open(ws)) ws->strip_seq = g_atomic_int_get(&ws->strip->seq); /* an old picture */
  strip_close(ws);
  gtk_widget_queue_draw(ws->top);
  ws->more_id = g_timeout_add(50, more_start, ws);
}

static void glass_start(WS *ws) {
  char *path = glass_path("changing");
  g_unlink(path); /* left over from an interrupted change */
  g_free(path);
  path = wall_path();
  GFile *wall = g_file_new_for_path(path);
  g_free(path);
  ws->wall_watch = g_file_monitor_file(wall, G_FILE_MONITOR_NONE, NULL, NULL);
  g_object_unref(wall);
  if (ws->wall_watch) g_signal_connect(ws->wall_watch, "changed", G_CALLBACK(on_wall_file), ws);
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
  live_start(ws);
}

static void glass_stop(WS *ws) {
  if (ws->more_id) g_source_remove(ws->more_id);
  more_free(ws->more);
  ws->more = NULL;
  if (ws->loading) g_cancellable_cancel(ws->loading);
  g_clear_object(&ws->loading);
  live_stop(ws);
  grow_stop(ws);
  strip_close(ws);
  if (ws->watch) {
    g_signal_handlers_disconnect_by_data(ws->watch, ws);
    g_object_unref(ws->watch);
  }
  if (ws->wall_watch) {
    g_signal_handlers_disconnect_by_data(ws->wall_watch, ws);
    g_object_unref(ws->wall_watch);
  }
  for (int i = 0; i < 3; i++)
    if (ws->pill[i].box) g_signal_handlers_disconnect_by_data(ws->pill[i].box, ws);
  if (ws->top) {
    if (ws->pill_tick) gtk_widget_remove_tick_callback(ws->top, ws->pill_tick);
    g_signal_handler_disconnect(ws->top, ws->top_draw);
    g_object_remove_weak_pointer(G_OBJECT(ws->top), (gpointer *)&ws->top);
  }
  if (ws->glass) cairo_surface_destroy(ws->glass);
  for (int i = 0; i < 3; i++) lens_free(ws->pill[i].lens);
  g_free(ws->back);
  g_free(ws->seen);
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
  ws->bar_x = 12;
  ws->bar_y = 8;
  for (size_t i = 0; i < n; i++)
    if (!strcmp(cfg[i].key, "bar-x")) ws->bar_x = atoi(cfg[i].value);
    else if (!strcmp(cfg[i].key, "bar-y")) ws->bar_y = atoi(cfg[i].value);
    else if (!strcmp(cfg[i].key, "min-workspaces")) ws->min_shown = CLAMP(atoi(cfg[i].value), 1, MAXWS);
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
