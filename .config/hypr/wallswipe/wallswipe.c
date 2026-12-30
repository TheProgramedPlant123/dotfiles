/* wallswipe: swipe three fingers up or down to change the wallpaper.
 *
 * hyprland.lua reports the fingers on Hyprland's event socket:
 *   custom>>wallswipe,start      custom>>wallswipe,move,DY,MS      custom>>wallswipe,end
 * A band of ASCII (band.frag) follows them, drawn on top of awww's wallpaper
 * and under everything else. When it has crossed the screen, awww gets the new
 * picture and this layer goes away again; it does nothing in between.
 *
 * Wallpaper Engine wallpapers come first in the list. Here they are pictures
 * like any other: the stills library.py made. player.c then plays the real one
 * between awww and this layer, which stays until it draws.
 */
#include "motion.h"
#include "order.h"
#include "player.h"
#include "strip.h"
#include <epoxy/gl.h>
#include <fcntl.h>
#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib/gstdio.h>
#include <gtk-layer-shell.h>
#include <gtk/gtk.h>
#include <malloc.h>
#include <math.h>
#include <string.h>
#include <sys/mman.h>
#include <utime.h>
#include <sys/wait.h>
#include <unistd.h>

#define AHEAD   2                /* pictures kept ready on each side */
#define CELL_W  9
#define CELL_H  16
#define BAND    0.46             /* height of the band, part of the screen */
#define FONT    "JetBrainsMono Nerd Font, monospace Bold"
static const char *RAMP[] = {" ", ".", ":", "-", "=", "+", "*", "#", "%", "@"};

typedef struct {
  char *path;
  guchar *px; /* RGBA, screen size; NULL = still loading */
  GLuint tex;
  gboolean bad;
} Pic;

#define REST_ON_BATTERY 0 /* 1: videos and web wallpapers freeze on battery */
#define CALM 6 /* s: at login everything starts at once; load neighbours after that */

static struct {
  gint64 born;
  char *dir, *wall, *cache; /* the folder, ~/Pictures/wallpaper.jpg, ~/.cache */
  char *live, *shop;   /* library.py's folder, Steam's folder */
  int w, h;
  GPtrArray *list;
  int cur;             /* place in the list, -1 = not in the folder */
  char *cur_path;      /* the picture on screen */
  GHashTable *pics;    /* path -> Pic */
  GThreadPool *loader, *saver;
  int saving;          /* changes being handed to awww */

  Motion m;
  gboolean on;         /* a swipe is on screen */
  gboolean waiting;    /* let go before the next picture was loaded */
  gboolean covered;    /* a live wallpaper is starting underneath */
  char *to_path;
  guint tick, hide_id;
  gint64 last_us;

  GtkWidget *win, *gl;
  GLuint prog, vao, glyphs;
  Strip *strip;
  int strip_state;     /* what the strip shows: 0 old, 1 band, 2 new, -1 unknown */

  GSocketConnection *conn;
  GDataInputStream *in;
} S;

static void refresh(void);
static void connect_events(void);
static void play(void);

/* ---------- pictures ---------- */

static void pic_free(gpointer data) {
  Pic *p = data;
  if (p->tex && S.gl && gtk_widget_get_realized(S.gl)) {
    gtk_gl_area_make_current(GTK_GL_AREA(S.gl));
    glDeleteTextures(1, &p->tex);
  }
  g_free(p->path);
  g_free(p->px);
  g_free(p);
}

typedef struct { char *path; int w, h; guchar *px; } Load;

static gboolean loaded(gpointer data) {
  Load *l = data;
  Pic *p = g_hash_table_lookup(S.pics, l->path);
  if (p && !p->px && l->w == S.w && l->h == S.h) {
    p->px = g_steal_pointer(&l->px);
    if (!p->px) {
      p->bad = TRUE;
      g_message("skipping %s (can't read it)", p->path);
      refresh(); /* get the one after it instead */
    }
    if (S.on) gtk_gl_area_queue_render(GTK_GL_AREA(S.gl));
    if (!S.on && !S.saving && !g_strcmp0(l->path, S.cur_path)) play();
  }
  g_free(l->px);
  g_free(l->path);
  g_free(l);
  return G_SOURCE_REMOVE;
}

/* fill the screen the way awww does: cover, centred */
static void load(gpointer data, gpointer unused) {
  Load *l = data;
  /* not ..._at_scale(): that needs the size first, and asking for it costs as much as loading */
  GdkPixbuf *all = gdk_pixbuf_new_from_file(l->path, NULL);
  if (all) {
    int iw = gdk_pixbuf_get_width(all), ih = gdk_pixbuf_get_height(all);
    double k = MAX((double)l->w / iw, (double)l->h / ih);
    int w = MAX(l->w, (int)lround(iw * k)), h = MAX(l->h, (int)lround(ih * k));
    GdkPixbuf *img = w == iw && h == ih ? g_object_ref(all) : gdk_pixbuf_scale_simple(all, w, h, GDK_INTERP_BILINEAR);
    g_object_unref(all);
    if (img && gdk_pixbuf_get_width(img) >= l->w && gdk_pixbuf_get_height(img) >= l->h) {
      const guchar *src = gdk_pixbuf_read_pixels(img);
      int row = gdk_pixbuf_get_rowstride(img), n = gdk_pixbuf_get_n_channels(img);
      int x0 = (gdk_pixbuf_get_width(img) - l->w) / 2, y0 = (gdk_pixbuf_get_height(img) - l->h) / 2;
      l->px = g_malloc((gsize)l->w * l->h * 4);
      guchar *out = l->px;
      for (int y = 0; y < l->h; y++) {
        const guchar *in = src + (gsize)(y + y0) * row + x0 * n;
        for (int x = 0; x < l->w; x++, in += n, out += 4) {
          int a = n == 4 ? in[3] : 255;
          for (int c = 0; c < 3; c++) out[c] = in[c] * a / 255;
          out[3] = 255;
        }
      }
    }
    if (img) g_object_unref(img);
  }
  g_idle_add(loaded, l);
}

static void want(const char *path) {
  if (g_hash_table_contains(S.pics, path)) return;
  Pic *p = g_new0(Pic, 1);
  p->path = g_strdup(path);
  g_hash_table_insert(S.pics, p->path, p);
  Load *l = g_new0(Load, 1);
  l->path = g_strdup(path);
  l->w = S.w;
  l->h = S.h;
  g_thread_pool_push(S.loader, l, NULL);
}

static Pic *pic(const char *path) { return path ? g_hash_table_lookup(S.pics, path) : NULL; }

/* the k-th wallpaper in that direction, stepping over unreadable files */
static const char *neighbour(int dir, int k) {
  int n = S.list->len, at = S.cur;
  for (int tries = 0; tries < n; tries++) {
    at = order_step(n, at, dir);
    if (at == S.cur) return NULL;
    Pic *p = pic(S.list->pdata[at]);
    if (p && p->bad) continue;
    if (--k == 0) return S.list->pdata[at];
  }
  return NULL;
}

static void preload(void) {
  GHashTable *keep = g_hash_table_new(g_str_hash, g_str_equal);
  g_hash_table_add(keep, S.cur_path);
  want(S.cur_path);
  for (int k = 1; k <= AHEAD; k++)
    for (int dir = 1; dir >= -1; dir -= 2) {
      const char *path = neighbour(dir, k);
      if (!path) continue;
      want(path);
      g_hash_table_add(keep, (gpointer)path);
    }
  GHashTableIter it;
  gpointer key, val;
  g_hash_table_iter_init(&it, S.pics);
  while (g_hash_table_iter_next(&it, &key, &val))
    if (!((Pic *)val)->bad && !g_hash_table_contains(keep, key)) g_hash_table_iter_remove(&it);
  g_hash_table_unref(keep);
}

/* look again at the folder and at which wallpaper is on (Super+W may have
 * changed it) */
static void refresh(void) {
  if (S.on || S.saving) return; /* done again when that's over */
  GPtrArray *list = order_all(S.live, S.dir);
  if (S.list) g_ptr_array_unref(S.list);
  S.list = list;
  S.cur = order_find(list, S.wall, S.cur_path);
  char *now = g_strdup(S.cur >= 0 ? list->pdata[S.cur] : S.wall);
  if (S.cur < 0) g_hash_table_remove(S.pics, S.wall); /* same name, new picture */
  g_free(S.cur_path);
  S.cur_path = now;
  preload();
  play();
  if (g_get_monotonic_time() - S.born > CALM * G_USEC_PER_SEC) player_near(neighbour(1, 1), neighbour(-1, 1));
}

/* ---------- handing the new wallpaper over ---------- */

typedef struct { char *path; guchar *px; int w, h; gboolean one_screen; } Save;

static gboolean hide(gpointer unused) {
  S.hide_id = 0;
  if (!S.on && !S.covered) gtk_widget_hide(S.win);
  return G_SOURCE_REMOVE;
}

static void leave(void) { /* the wallpaper below is right again: get out of the way */
  if (S.strip) g_atomic_int_set(&S.strip->active, 0);
  if (!S.covered && !S.hide_id) S.hide_id = g_timeout_add(120, hide, NULL);
}

/* the still stays on top until the live wallpaper under it draws; one that was
 * loaded already is there at once, before awww has the still */
static void cover(gboolean on) {
  S.covered = on;
  if (on) {
    if (S.hide_id) g_source_remove(S.hide_id);
    S.hide_id = 0;
    gtk_widget_show(S.win);
    gtk_gl_area_queue_render(GTK_GL_AREA(S.gl));
  } else if (!S.on && player_visible()) {
    if (S.hide_id) g_source_remove(S.hide_id);
    S.hide_id = g_timeout_add(35, hide, NULL); /* two frames, for it to reach the screen */
  } else if (!S.on && !S.saving) {
    leave();
  }
}

static gboolean tidy(gpointer unused) { /* the big pictures leave holes in the memory; hand them back */
  if (!S.on && !S.saving) malloc_trim(0);
  return G_SOURCE_REMOVE;
}

static gboolean saved(gpointer data) {
  g_timeout_add_seconds(2, tidy, NULL); /* the next pictures are loaded by then */
  S.saving--;
  if (!S.on && !S.saving) {
    leave();
    refresh();
  }
  return G_SOURCE_REMOVE;
}

static void run(const char *const *argv) {
  GError *err = NULL;
  if (!g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL, NULL, &err)) {
    g_warning("%s: %s", argv[0], err->message);
    g_error_free(err);
  }
}

static void save(gpointer data, gpointer unused) {
  Save *s = data;

  /* the same picture as on screen, so nothing shifts when this layer goes */
  char *shown = g_build_filename(S.cache, "wallswipe", "shown.png", NULL);
  GdkPixbuf *px = gdk_pixbuf_new_from_data(s->px, GDK_COLORSPACE_RGB, TRUE, 8, s->w, s->h, s->w * 4, NULL, NULL);
  gboolean ok = s->one_screen && gdk_pixbuf_save(px, shown, "png", NULL, "compression", "1", NULL);
  run((const char *[]){"awww", "img", ok ? shown : s->path, "--transition-type", "none", NULL});
  g_object_unref(px);
  g_free(shown);

  /* for the lock screen, the bar and the next login */
  char *tmp = g_strconcat(S.wall, ".new", NULL);
  GFile *from = g_file_new_for_path(s->path), *to = g_file_new_for_path(tmp);
  GError *err = NULL;
  /* the copy keeps the old date, but the lock screen draws its glass again only for a newer picture */
  if (!g_file_copy(from, to, G_FILE_COPY_OVERWRITE | G_FILE_COPY_TARGET_DEFAULT_PERMS, NULL, NULL, NULL, &err) ||
      g_utime(tmp, NULL) || g_rename(tmp, S.wall)) {
    g_warning("can't save the wallpaper: %s", err ? err->message : "rename failed");
    g_clear_error(&err);
    g_unlink(tmp);
  }
  g_object_unref(from);
  g_object_unref(to);
  g_free(tmp);

  /* the lock screen's colour, like wallpaper-picker.sh does */
  guint64 sum[3] = {0, 0, 0}, n = (guint64)s->w * s->h;
  for (guint64 i = 0; i < n; i++)
    for (int c = 0; c < 3; c++) sum[c] += s->px[i * 4 + c];
  char *edit = g_strdup_printf("s/color = rgb([0-9A-Fa-f]\\{6\\})/color = rgb(%02X%02X%02X)/g",
                               (int)(sum[0] / n), (int)(sum[1] / n), (int)(sum[2] / n));
  char *lock = g_build_filename(g_get_home_dir(), ".config/hypr/hyprlock.conf", NULL);
  if (g_file_test(lock, G_FILE_TEST_EXISTS)) run((const char *[]){"sed", "-i", edit, lock, NULL});
  g_free(lock);
  g_free(edit);

  g_free(s->path);
  g_free(s->px);
  g_free(s);
  g_idle_add(saved, NULL);
}

static int place(const char *path) {
  for (guint i = 0; i < S.list->len; i++)
    if (!strcmp(S.list->pdata[i], path)) return i;
  return -1;
}

/* the band has crossed the screen: the new wallpaper is the wallpaper now */
static void change(void) {
  Save *s = g_new0(Save, 1);
  s->path = g_strdup(S.to_path);
  s->w = S.w;
  s->h = S.h;
  s->px = g_memdup2(pic(S.to_path)->px, (gsize)S.w * S.h * 4);
  s->one_screen = gdk_display_get_n_monitors(gdk_display_get_default()) == 1;
  g_free(S.cur_path);
  S.cur_path = g_steal_pointer(&S.to_path);
  S.cur = place(S.cur_path);
  S.saving++;
  g_thread_pool_push(S.saver, s, NULL);
  preload();
  play();
}

/* ---------- drawing ---------- */

static gboolean ready(void) {
  Pic *p = pic(S.to_path);
  return p && p->px;
}

static GLuint shader(GLenum type, const char *src) {
  GLuint s = glCreateShader(type);
  GLint ok;
  glShaderSource(s, 1, &src, NULL);
  glCompileShader(s);
  glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[2048];
    glGetShaderInfoLog(s, sizeof log, NULL, log);
    g_error("shader: %s", log);
  }
  return s;
}

/* one row of characters, white on black */
static GLuint draw_glyphs(void) {
  int n = G_N_ELEMENTS(RAMP), k = 2, w = CELL_W * k * n, h = CELL_H * k;
  cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  cairo_t *cr = cairo_create(sf);
  cairo_set_source_rgb(cr, 1, 1, 1);
  PangoLayout *lay = pango_cairo_create_layout(cr);
  PangoFontDescription *fd = pango_font_description_from_string(FONT);
  pango_font_description_set_absolute_size(fd, CELL_H * k * 0.86 * PANGO_SCALE);
  pango_layout_set_font_description(lay, fd);
  for (int i = 0; i < n; i++) {
    int tw, th;
    pango_layout_set_text(lay, RAMP[i], -1);
    pango_layout_get_pixel_size(lay, &tw, &th);
    cairo_save(cr);
    cairo_rectangle(cr, i * CELL_W * k, 0, CELL_W * k, h);
    cairo_clip(cr);
    cairo_move_to(cr, (i + 0.5) * CELL_W * k - tw / 2.0, (h - th) / 2.0);
    pango_cairo_show_layout(cr, lay);
    cairo_restore(cr);
  }
  pango_font_description_free(fd);
  g_object_unref(lay);
  cairo_destroy(cr);
  cairo_surface_flush(sf);
  GLuint tex;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_BGRA, GL_UNSIGNED_BYTE, cairo_image_surface_get_data(sf));
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  cairo_surface_destroy(sf);
  return tex;
}

static void on_gl_realize(GtkWidget *w, gpointer data) {
  gtk_gl_area_make_current(GTK_GL_AREA(w));
  if (gtk_gl_area_get_error(GTK_GL_AREA(w)))
    g_error("no OpenGL: %s", gtk_gl_area_get_error(GTK_GL_AREA(w))->message);
  char *exe = g_file_read_link("/proc/self/exe", NULL), *dir = g_path_get_dirname(exe);
  char *path = g_build_filename(dir, "band.frag", NULL), *frag = NULL;
  if (!g_file_get_contents(path, &frag, NULL, NULL)) g_error("can't read %s", path);
  GLuint vs = shader(GL_VERTEX_SHADER,
                     "#version 150\nout vec2 uv;\nvoid main() {\n"
                     "  vec2 c = vec2(gl_VertexID & 1, gl_VertexID >> 1);\n"
                     "  uv = vec2(c.x, 1.0 - c.y);\n  gl_Position = vec4(c * 2.0 - 1.0, 0.0, 1.0);\n}");
  GLuint fs = shader(GL_FRAGMENT_SHADER, frag);
  GLint ok;
  S.prog = glCreateProgram();
  glAttachShader(S.prog, vs);
  glAttachShader(S.prog, fs);
  glLinkProgram(S.prog);
  glGetProgramiv(S.prog, GL_LINK_STATUS, &ok);
  if (!ok) g_error("the shader doesn't link");
  glDeleteShader(vs);
  glDeleteShader(fs);
  glGenVertexArrays(1, &S.vao);
  S.glyphs = draw_glyphs();
  g_free(frag);
  g_free(path);
  g_free(dir);
  g_free(exe);
}

static void bind(int unit, const char *name, Pic *p) {
  glActiveTexture(GL_TEXTURE0 + unit);
  if (!p->tex) {
    glGenTextures(1, &p->tex);
    glBindTexture(GL_TEXTURE_2D, p->tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, S.w, S.h, 0, GL_RGBA, GL_UNSIGNED_BYTE, p->px);
    glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  }
  glBindTexture(GL_TEXTURE_2D, p->tex);
  glUniform1i(glGetUniformLocation(S.prog, name), unit);
}

/* give the bar the part of the picture that is behind it */
static void share(double p) {
  if (!S.strip) return;
  int w = S.strip->w, h = S.strip->h;
  /* is the band at the top of the screen now? (the same sums as band.frag;
   * distances are from the edge where the band comes in) */
  double band = BAND * S.h, front = S.h + CELL_H - p * (S.h + band + 2 * CELL_H);
  double near = S.m.dir > 0 ? 0 : S.h - h, far = S.m.dir > 0 ? h : S.h;
  int state = p <= 0 || front >= far + CELL_H ? 0 : p >= 1 || front + band <= near - CELL_H ? 2 : 1;
  if (state != 1 && state == S.strip_state) return;
  static guchar *buf;
  if (!buf) buf = g_malloc((gsize)w * h * 4);
  glPixelStorei(GL_PACK_ALIGNMENT, 4);
  glReadPixels(0, S.h - h, w, h, GL_RGBA, GL_UNSIGNED_BYTE, buf);
  guchar *out = (guchar *)(S.strip + 1);
  for (int y = 0; y < h; y++) memcpy(out + (gsize)y * w * 4, buf + (gsize)(h - 1 - y) * w * 4, w * 4);
  g_atomic_int_inc(&S.strip->seq);
  S.strip_state = state;
}

static gboolean on_render(GtkGLArea *area, GdkGLContext *ctx, gpointer data) {
  Pic *a = pic(S.cur_path), *b = pic(S.to_path);
  if (!a || !a->px) {
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    return TRUE;
  }
  double p = S.on && b && b->px ? S.m.p : 0;
  if (!b || !b->px) b = a;
  glViewport(0, 0, S.w, S.h);
  glDisable(GL_BLEND);
  glUseProgram(S.prog);
  bind(0, "from_pic", a);
  bind(1, "to_pic", b);
  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, S.glyphs);
  glUniform1i(glGetUniformLocation(S.prog, "glyphs"), 2);
  glUniform2f(glGetUniformLocation(S.prog, "res"), S.w, S.h);
  glUniform2f(glGetUniformLocation(S.prog, "cell"), CELL_W, CELL_H);
  glUniform1f(glGetUniformLocation(S.prog, "count"), G_N_ELEMENTS(RAMP));
  glUniform1f(glGetUniformLocation(S.prog, "BAND"), BAND);
  glUniform1f(glGetUniformLocation(S.prog, "p"), p);
  glUniform1f(glGetUniformLocation(S.prog, "dir"), S.m.dir);
  glBindVertexArray(S.vao);
  glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
  if (S.on) share(p);
  return TRUE;
}

/* ---------- the swipe ---------- */

static void swipe_over(gboolean changed) {
  S.on = S.waiting = FALSE;
  if (changed) {
    change();
  } else {
    g_clear_pointer(&S.to_path, g_free);
    if (!S.saving) {
      leave();
      refresh();
    }
  }
  player_hold(FALSE);
}

/* the band has left the screen already: the rest of the glide shows nothing new
 * (the same sums as band.frag, for the first and last row of characters) */
static gboolean band_gone(void) {
  double band = BAND * S.h, front = S.h + CELL_H - S.m.p * (S.h + band + 2 * CELL_H);
  double first = CELL_H / 2.0, last = ((S.h - 1) / CELL_H + 0.5) * CELL_H;
  if (S.m.dir < 0) {
    double t = first;
    first = S.h - last;
    last = S.h - t;
  }
  return S.m.target > 0.5 ? S.m.v >= 0 && first - front >= band : S.m.v <= 0 && last <= front;
}

static gboolean on_tick(GtkWidget *w, GdkFrameClock *clock, gpointer data) {
  gint64 now = gdk_frame_clock_get_frame_time(clock);
  double dt = S.last_us ? CLAMP((now - S.last_us) / 1e6, 0, 0.05) : 1.0 / 60;
  S.last_us = now;
  if (S.waiting) {
    Pic *p = pic(S.to_path);
    if (p && !p->bad && !p->px) return G_SOURCE_CONTINUE;
    S.waiting = FALSE;
    if (!p || p->bad) S.m.target = 0;
  }
  if (S.m.moving) { /* one more frame follows, so the end is really drawn */
    if (motion_step(&S.m, dt) && band_gone()) {
      S.m.p = S.m.target;
      S.m.moving = FALSE;
    }
    gtk_gl_area_queue_render(GTK_GL_AREA(S.gl));
    return G_SOURCE_CONTINUE;
  }
  S.tick = 0;
  swipe_over(S.m.target > 0.5);
  return G_SOURCE_REMOVE;
}

static void stop_tick(void) {
  if (S.tick) gtk_widget_remove_tick_callback(S.gl, S.tick);
  S.tick = 0;
}

/* which wallpaper the band is uncovering */
static void aim(void) {
  const char *path = neighbour(S.m.dir, 1);
  if (g_strcmp0(path, S.to_path)) {
    g_free(S.to_path);
    S.to_path = g_strdup(path);
    S.strip_state = -1;
  }
}

/* Super+W's growing circle is still running */
static gboolean circle_running(void) {
  char *path = g_build_filename(S.cache, "liquid", "changing", NULL);
  GStatBuf st;
  gboolean yes = !g_stat(path, &st) && g_get_real_time() / 1000000 - st.st_mtime < 6;
  g_free(path);
  return yes;
}

/* the current wallpaper, if it is a live one; its still has to be loaded, to cover the start */
static void play(void) {
  Pic *p = pic(S.cur_path);
  player_show(p && p->px && !circle_running() ? S.cur_path : NULL);
}

static void swipe_start(void) {
  if (S.on) { /* the last swipe is still gliding: finish it now */
    stop_tick();
    swipe_over(S.m.target > 0.5 && !S.m.held && ready());
  }
  Pic *now = pic(S.cur_path);
  if (circle_running() || !now || !now->px) return;
  if (S.hide_id) g_source_remove(S.hide_id);
  S.hide_id = 0;
  S.on = TRUE;
  player_hold(TRUE);
  S.strip_state = -1;
  motion_begin(&S.m);
  aim();
  if (S.strip) {
    g_atomic_int_set(&S.strip->active, 1);
    char *mark = g_build_filename(S.cache, "liquid", "swipe", NULL);
    g_file_set_contents_full(mark, "1\n", 2, G_FILE_SET_CONTENTS_NONE, 0644, NULL);
    g_free(mark);
  }
  gtk_widget_show(S.win);
  gtk_gl_area_queue_render(GTK_GL_AREA(S.gl));
}

static void swipe_move(double dy, double ms) {
  if (!S.on || !S.m.held) return;
  motion_drag(&S.m, dy, ms);
  aim();
  gtk_gl_area_queue_render(GTK_GL_AREA(S.gl));
}

static void swipe_end(double ms) {
  if (!S.on || !S.m.held) return;
  motion_release(&S.m, ms);
  if (!S.to_path) S.m.p = S.m.target = 0; /* only one wallpaper in the folder */
  else if (!ready()) {
    S.m.p = S.m.v = 0;
    S.waiting = S.m.target > 0.5;
  }
  S.last_us = 0;
  if (!S.tick) S.tick = gtk_widget_add_tick_callback(S.gl, on_tick, NULL, NULL);
}

/* ---------- listening to Hyprland ---------- */

static gboolean reconnect(gpointer data) {
  connect_events();
  return G_SOURCE_REMOVE;
}

static void on_line(GObject *src, GAsyncResult *res, gpointer data) {
  char *line = g_data_input_stream_read_line_finish(G_DATA_INPUT_STREAM(src), res, NULL, NULL);
  if (!line) {
    if (S.on && S.m.held) swipe_end(1e18); /* fingers unknown: let go */
    g_clear_object(&S.in);
    g_clear_object(&S.conn);
    g_timeout_add_seconds(2, reconnect, NULL);
    return;
  }
  const char *cmd = line;
  if (g_str_has_prefix(cmd, "custom>>wallswipe,")) {
    cmd += strlen("custom>>wallswipe,");
    char **arg = g_strsplit(cmd, ",", 3);
    int n = g_strv_length(arg);
    if (!strcmp(arg[0], "start")) swipe_start();
    else if (!strcmp(arg[0], "move") && n == 3)
      swipe_move(g_ascii_strtod(arg[1], NULL), g_ascii_strtod(arg[2], NULL));
    else if (!strcmp(arg[0], "end")) swipe_end(n > 1 ? g_ascii_strtod(arg[1], NULL) : 0);
    g_strfreev(arg);
  }
  g_free(line);
  /* not a higher priority: that would starve GDK's own reading and hang both */
  g_data_input_stream_read_line_async(S.in, G_PRIORITY_DEFAULT, NULL, on_line, NULL);
}

static void connect_events(void) {
  const char *rt = g_getenv("XDG_RUNTIME_DIR"), *sig = g_getenv("HYPRLAND_INSTANCE_SIGNATURE");
  if (!rt || !sig) g_error("not running under Hyprland");
  char *path = g_build_filename(rt, "hypr", sig, ".socket2.sock", NULL);
  GSocketClient *client = g_socket_client_new();
  GSocketAddress *addr = g_unix_socket_address_new(path);
  S.conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
  g_object_unref(addr);
  g_object_unref(client);
  g_free(path);
  if (!S.conn) {
    g_timeout_add_seconds(2, reconnect, NULL);
    return;
  }
  S.in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(S.conn)));
  g_data_input_stream_read_line_async(S.in, G_PRIORITY_DEFAULT, NULL, on_line, NULL);
}

/* ---------- start ---------- */

static guint refresh_id;

static gboolean refresh_later(gpointer data) {
  refresh_id = 0;
  refresh();
  return G_SOURCE_REMOVE;
}

static gboolean calm(gpointer data) {
  refresh();
  return G_SOURCE_REMOVE;
}

static void on_files(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  if (refresh_id) g_source_remove(refresh_id);
  refresh_id = g_timeout_add(400, refresh_later, NULL);
}

static void watch(const char *path, gboolean dir, GCallback then) {
  GFile *f = g_file_new_for_path(path);
  GFileMonitor *m = dir ? g_file_monitor_directory(f, G_FILE_MONITOR_NONE, NULL, NULL)
                        : g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, NULL);
  if (m) g_signal_connect(m, "changed", then, NULL);
  g_object_unref(f);
}

/* ---------- live wallpapers ---------- */

static void on_circle(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  if (circle_running()) player_show(NULL); /* or it would hide Super+W's circle */
}

static guint library_id;
static gboolean library(gpointer data);

static void library_done(GPid pid, int status, gpointer data) {
  g_spawn_close_pid(pid);
  /* the screen was off or not ready */
  if (WIFEXITED(status) && WEXITSTATUS(status) == 75 && !library_id) library_id = g_timeout_add_seconds(60, library, NULL);
}

static gboolean library(gpointer data) {
  library_id = 0;
  char *exe = g_file_read_link("/proc/self/exe", NULL), *dir = g_path_get_dirname(exe);
  char *path = g_build_filename(dir, "library.py", NULL), *argv[] = {
      "/bin/sh", "-c", "exec \"$0\" >\"$XDG_RUNTIME_DIR/wallswipe-library.log\" 2>&1", path, NULL};
  GError *err = NULL;
  GPid pid;
  if (g_spawn_async(NULL, argv, NULL, G_SPAWN_DO_NOT_REAP_CHILD, NULL, NULL, &pid, &err)) {
    g_child_watch_add(pid, library_done, NULL);
  } else {
    g_message("%s", err->message);
    g_error_free(err);
  }
  g_free(path);
  g_free(dir);
  g_free(exe);
  return G_SOURCE_REMOVE;
}

static void on_steam(GFileMonitor *m, GFile *f, GFile *other, GFileMonitorEvent ev, gpointer data) {
  if (library_id) g_source_remove(library_id);
  library_id = g_timeout_add_seconds(10, library, NULL); /* when the downloads have calmed down */
}

static void on_power(GDBusProxy *power, GVariant *changed, char **gone, gpointer data) {
  GVariant *v = g_dbus_proxy_get_cached_property(power, "OnBattery");
  if (!v) return;
  player_battery(REST_ON_BATTERY && g_variant_get_boolean(v));
  g_variant_unref(v);
}

static void power_open(void) {
  GDBusProxy *power = g_dbus_proxy_new_for_bus_sync(
      G_BUS_TYPE_SYSTEM, G_DBUS_PROXY_FLAGS_NONE, NULL, "org.freedesktop.UPower", "/org/freedesktop/UPower",
      "org.freedesktop.UPower", NULL, NULL);
  if (!power) return; /* then it is never on battery */
  g_signal_connect(power, "g-properties-changed", G_CALLBACK(on_power), NULL);
  on_power(power, NULL, NULL, NULL);
}

static void share_open(void) {
  char *path = g_build_filename(g_get_user_runtime_dir(), "wallswipe-strip", NULL);
  int h = MIN(STRIP_ROWS, S.h), fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  gsize size = STRIP_BYTES(S.w, h);
  if (fd >= 0 && !ftruncate(fd, size)) {
    void *at = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (at != MAP_FAILED) {
      S.strip = at;
      S.strip->w = S.w;
      S.strip->h = h;
      g_atomic_int_set(&S.strip->seq, 0); /* before active: the bar sees we restarted */
      g_atomic_int_set(&S.strip->active, 0);
      S.strip->magic = STRIP_MAGIC;
    }
  }
  if (fd >= 0) close(fd);
  g_free(path);
}

static void restart(void) {
  player_show(NULL); /* they would stay behind */
  player_near(NULL, NULL);
  char *exe = g_file_read_link("/proc/self/exe", NULL);
  execl(exe, "wallswipe", NULL);
}

/* another screen size: simplest is to start afresh */
static void on_screen(GdkMonitor *mon, GParamSpec *spec, gpointer data) {
  GdkRectangle r;
  gdk_monitor_get_geometry(mon, &r);
  if (r.width < 1 || (r.width == S.w && r.height == S.h)) return;
  restart();
}

/* our screen was switched off or unplugged: everything on it is lost, so start
 * afresh when there is one again */
static gboolean lost;
static void on_gone(GdkDisplay *d, GdkMonitor *m, gpointer mon) {
  if (m == mon) lost = TRUE;
}
static void on_back(GdkDisplay *d, GdkMonitor *m, gpointer data) {
  if (lost) restart();
}

int main(int argc, char **argv) {
  g_set_prgname("wallswipe");
  gtk_init(&argc, &argv);
  if (!gtk_layer_is_supported()) g_error("this desktop has no layer-shell");
  const char *home = g_get_home_dir();
  S.born = g_get_monotonic_time();
  S.dir = g_build_filename(home, "Pictures", "Wallpapers", "Wallpapers", NULL);
  S.wall = g_build_filename(home, "Pictures", "wallpaper.jpg", NULL);
  S.cache = g_strdup(g_get_user_cache_dir());
  char *own = g_build_filename(S.cache, "wallswipe", NULL), *glass = g_build_filename(S.cache, "liquid", NULL);
  g_mkdir_with_parents(own, 0755);
  g_mkdir_with_parents(glass, 0755);
  S.live = g_build_filename(own, "live", NULL);
  S.shop = g_build_filename(home, ".local/share/Steam/steamapps/workshop", NULL);
  g_mkdir_with_parents(S.live, 0755);
  char *tmp = g_build_filename(g_get_user_runtime_dir(), "wallswipe-player", NULL);
  char *exe = g_file_read_link("/proc/self/exe", NULL), *here = g_path_get_dirname(exe), *slide = g_build_filename(here, "slide.so", NULL);
  char *circle = g_build_filename(glass, "changing", NULL), *listed = g_build_filename(S.live, "list", NULL);
  char *items = g_build_filename(S.shop, "content/431960", NULL), *acf = g_build_filename(S.shop, "appworkshop_431960.acf", NULL);
  g_free(own);
  g_free(glass);

  GdkMonitor *mon = gdk_display_get_monitor(gdk_display_get_default(), 0);
  GdkRectangle r;
  gdk_monitor_get_geometry(mon, &r);
  S.w = r.width;
  S.h = r.height;
  player_init(S.live, tmp, slide, S.h, cover);
  g_free(tmp);
  g_free(slide);
  g_free(here);
  g_free(exe);
  g_signal_connect(mon, "notify::geometry", G_CALLBACK(on_screen), NULL);
  g_signal_connect(gdk_display_get_default(), "monitor-removed", G_CALLBACK(on_gone), mon);
  g_signal_connect(gdk_display_get_default(), "monitor-added", G_CALLBACK(on_back), NULL);
  share_open();

  S.pics = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, pic_free);
  S.loader = g_thread_pool_new(load, NULL, 1, FALSE, NULL);
  S.saver = g_thread_pool_new(save, NULL, 1, FALSE, NULL);

  S.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
  gtk_layer_init_for_window(GTK_WINDOW(S.win));
  gtk_layer_set_namespace(GTK_WINDOW(S.win), "wallswipe");
  gtk_layer_set_layer(GTK_WINDOW(S.win), GTK_LAYER_SHELL_LAYER_BOTTOM);
  gtk_layer_set_monitor(GTK_WINDOW(S.win), mon);
  gtk_layer_set_exclusive_zone(GTK_WINDOW(S.win), -1);
  for (int e = 0; e < GTK_LAYER_SHELL_EDGE_ENTRY_NUMBER; e++) gtk_layer_set_anchor(GTK_WINDOW(S.win), e, TRUE);
  S.gl = gtk_gl_area_new();
  gtk_gl_area_set_auto_render(GTK_GL_AREA(S.gl), FALSE);
  g_signal_connect(S.gl, "realize", G_CALLBACK(on_gl_realize), NULL);
  g_signal_connect(S.gl, "render", G_CALLBACK(on_render), NULL);
  gtk_container_add(GTK_CONTAINER(S.win), S.gl);
  cairo_region_t *none = cairo_region_create();
  gtk_widget_realize(S.win);
  gtk_widget_input_shape_combine_region(S.win, none); /* clicks go through */
  cairo_region_destroy(none);
  gtk_widget_show(S.gl);
  gtk_widget_realize(S.gl); /* get OpenGL ready now, not at the first swipe */

  power_open(); /* before the first one starts */
  refresh();
  watch(S.dir, TRUE, G_CALLBACK(on_files));
  watch(S.wall, FALSE, G_CALLBACK(on_files));
  watch(listed, FALSE, G_CALLBACK(on_files));
  watch(circle, FALSE, G_CALLBACK(on_circle));
  watch(items, TRUE, G_CALLBACK(on_steam));
  watch(acf, FALSE, G_CALLBACK(on_steam));
  connect_events();
  library(NULL); /* what was subscribed to in the meantime */
  g_timeout_add_seconds(CALM + 1, calm, NULL);
  g_timeout_add_seconds(600, player_breathe, NULL);
  gtk_main();
  return 0;
}
