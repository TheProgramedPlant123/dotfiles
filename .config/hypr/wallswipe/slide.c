/* Loaded into linux-wallpaperengine (LD_PRELOAD) by player.c.
 *
 * Starting a wallpaper takes a second or more, so player.c starts the next and
 * the previous one early. The player can't be told to stay hidden; this parks
 * its layer just below the screen and moves it when player.c says so on the
 * socket LIVE_FD: "S" show, "H" hide. Answers: "h" once there is a layer that
 * obeys, "d" when it has drawn a few pictures, "k" when a move was sent.
 *
 * It also gives the bar's glass the top of every picture that is on screen.
 */
#define _GNU_SOURCE
#include "strip.h"
#include <EGL/egl.h>
#include <GL/glcorearb.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>

enum { CREATE_SURFACE, CREATE_REGION };                          /* wl_compositor */
enum { ATTACH = 1, FRAME = 3, SET_INPUT = 5, COMMIT = 6 };       /* wl_surface */
enum { SET_MARGIN = 3 };                                         /* zwlr_layer_surface_v1 */
#define DRAWN 5 /* pictures; the first ones can still be empty */

static struct wl_proxy *compositor, *layer, *surface;
static uint32_t id; /* of the surface: OpenGL uses a handle of its own for it */
static int fd = -1, height, drawing, pictures;
static volatile int hidden;
/* held from attaching a picture to committing it, or a move would send half of it */
static pthread_mutex_t frame = PTHREAD_MUTEX_INITIALIZER;

static struct wl_proxy *ask(struct wl_proxy *p, uint32_t op, const struct wl_interface *made, union wl_argument *a) {
  return wl_proxy_marshal_array_flags(p, op, made, wl_proxy_get_version(p), 0, a);
}

static void answer(char c) {
  while (write(fd, &c, 1) < 0 && errno == EINTR) {}
}

static void move(int y) {
  union wl_argument a[4] = {{.i = y}, {.i = 0}, {.i = -y}, {.i = 0}}; /* top right bottom left */
  hidden = y != 0;
  ask(layer, SET_MARGIN, NULL, a);
}

static void *orders(void *unused) {
  char c;
  for (;;) {
    ssize_t n = read(fd, &c, 1);
    if (n < 0 && errno == EINTR) continue;
    if (n < 1) _exit(0); /* whoever started us is gone: don't stay on screen */
    pthread_mutex_lock(&frame);
    move(c == 'S' ? 0 : height);
    ask(surface, COMMIT, NULL, NULL);
    wl_display_flush(wl_proxy_get_display(layer));
    pthread_mutex_unlock(&frame);
    answer('k');
  }
}

static void no_clicks(void) { /* or mouse movements pile up while it is frozen */
  union wl_argument a[1] = {{.o = NULL}};
  if (!compositor) return;
  struct wl_proxy *none = ask(compositor, CREATE_REGION, &wl_region_interface, a);
  a[0].o = (struct wl_object *)none;
  ask(surface, SET_INPUT, NULL, a);
  wl_proxy_marshal_array_flags(none, 0, NULL, wl_proxy_get_version(none), WL_MARSHAL_FLAG_DESTROY, NULL);
}

/* Off screen, the desktop never says "now draw the next one"; ask it for a
 * plain echo instead, or the player would stop at its first picture. */
static struct wl_proxy *echo(struct wl_proxy *p, const struct wl_interface *made, union wl_argument *a) {
  struct wl_display *d = wl_proxy_create_wrapper(wl_proxy_get_display(p));
  wl_proxy_set_queue((struct wl_proxy *)d, wl_proxy_get_queue(p));
  struct wl_proxy *r = wl_proxy_marshal_array_flags((struct wl_proxy *)d, 0, made, 1, 0, a);
  wl_proxy_wrapper_destroy(d);
  return r;
}

/* every request of the player and its libraries passes through here */
struct wl_proxy *wl_proxy_marshal_flags(struct wl_proxy *p, uint32_t op, const struct wl_interface *made,
                                        uint32_t version, uint32_t flags, ...) {
  const struct wl_interface *is = wl_proxy_get_interface(p);
  union wl_argument a[20];
  int n = 0;
  va_list ap;
  va_start(ap, flags);
  for (const char *s = is->methods[op].signature; *s && n < 20; s++) switch (*s) {
      case 'i': case 'h': a[n++].i = va_arg(ap, int32_t); break;
      case 'u': a[n++].u = va_arg(ap, uint32_t); break;
      case 'f': a[n++].f = va_arg(ap, wl_fixed_t); break;
      case 's': a[n++].s = va_arg(ap, const char *); break;
      case 'o': case 'n': a[n++].o = va_arg(ap, struct wl_object *); break;
      case 'a': a[n++].a = va_arg(ap, struct wl_array *); break;
    }
  va_end(ap);

  int ours = id && !strcmp(is->name, "wl_surface") && wl_proxy_get_id(p) == id;
  if (ours && op == FRAME && hidden) return echo(p, made, a);
  if (ours && op == ATTACH && !drawing) {
    pthread_mutex_lock(&frame);
    drawing = 1;
  }
  struct wl_proxy *r = wl_proxy_marshal_array_flags(p, op, made, version, flags, a);
  if (ours && op == COMMIT && drawing) {
    drawing = 0;
    pthread_mutex_unlock(&frame);
    if (++pictures == DRAWN) answer('d');
  }

  if (op == CREATE_SURFACE && !strcmp(is->name, "wl_compositor")) compositor = p;
  const char *f = getenv("LIVE_FD"), *h = getenv("LIVE_HEIGHT");
  if (r && !layer && op == 0 && f && h && !strcmp(is->name, "zwlr_layer_shell_v1")) {
    pthread_t t;
    layer = r;
    surface = (struct wl_proxy *)a[1].o;
    id = wl_proxy_get_id(surface);
    fd = atoi(f);
    height = atoi(h);
    no_clicks();
    move(height);
    if (!pthread_create(&t, NULL, orders, NULL)) answer('h');
  }
  return r;
}

/* ---------- the top of each picture, for the bar's glass ---------- */

#define GL(X) \
  X(PFNGLGETINTEGERVPROC, glGetIntegerv) X(PFNGLGENBUFFERSPROC, glGenBuffers) X(PFNGLBINDBUFFERPROC, glBindBuffer) \
  X(PFNGLBUFFERDATAPROC, glBufferData) X(PFNGLREADPIXELSPROC, glReadPixels) X(PFNGLPIXELSTOREIPROC, glPixelStorei) \
  X(PFNGLBINDFRAMEBUFFERPROC, glBindFramebuffer) X(PFNGLMAPBUFFERRANGEPROC, glMapBufferRange) \
  X(PFNGLUNMAPBUFFERPROC, glUnmapBuffer) X(PFNGLGETBUFFERPARAMETERIVPROC, glGetBufferParameteriv)
#define DECLARE(type, name) static type name##_;
GL(DECLARE)

static Strip *live;
static int bar = -1;
static GLuint buffer;

static char *runtime(char *out, size_t n, const char *name) {
  const char *dir = getenv("XDG_RUNTIME_DIR");
  return dir && snprintf(out, n, "%s/%s", dir, name) < (int)n ? out : NULL;
}

static int bar_there(void) { /* else reading the picture back is for nothing */
  static unsigned tries;
  struct sockaddr_un at = {.sun_family = AF_UNIX};
  if (bar >= 0) return 1;
  if (tries++ % 30 || !runtime(at.sun_path, sizeof at.sun_path, "wallswipe-bar")) return 0; /* about once a second */
  bar = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
  if (bar >= 0 && connect(bar, (struct sockaddr *)&at, sizeof at)) {
    close(bar);
    bar = -1;
  }
  return bar >= 0;
}

static int live_open(int w, int h) {
  char path[256];
  struct stat st;
  if (live) return live->w == (guint32)w && live->h == (guint32)h;
  int f = runtime(path, sizeof path, "wallswipe-live") ? open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0600) : -1;
  if (f < 0) return 0;
  off_t size = LIVE_BYTES(w, h);
  /* never make it smaller: the bar may be reading it */
  if (!fstat(f, &st) && (st.st_size >= size || !ftruncate(f, size))) {
    void *at = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, f, 0);
    if (at != MAP_FAILED) {
      live = at;
      live->w = w;
      live->h = h;
      live->magic = STRIP_MAGIC;
    }
  }
  close(f);
  return live != NULL;
}

/* ask for the top rows; the graphics chip copies them when the picture is done */
static int live_ask(EGLDisplay d, EGLSurface s, int *w, int *h) {
  static int gl; /* 1 ready, -1 not possible */
  EGLint sw = 0, sh = 0;
  if (!layer || hidden || gl < 0 || !bar_there()) return 0;
  if (!gl) {
#define FIND(type, name) name##_ = (type)eglGetProcAddress(#name);
    GL(FIND)
#define MISSING(type, name) || !name##_
    gl = 0 GL(MISSING) ? -1 : 1;
    if (gl < 0) return 0;
  }
  eglQuerySurface(d, s, EGL_WIDTH, &sw);
  eglQuerySurface(d, s, EGL_HEIGHT, &sh);
  *w = sw;
  *h = sh < STRIP_ROWS ? sh : STRIP_ROWS;
  if (sw < 1 || sh < 1 || !live_open(*w, *h)) return 0;

  GLint pack, frm, align, row, skip_x, skip_y;
  glGetIntegerv_(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
  glGetIntegerv_(GL_READ_FRAMEBUFFER_BINDING, &frm);
  glGetIntegerv_(GL_PACK_ALIGNMENT, &align);
  glGetIntegerv_(GL_PACK_ROW_LENGTH, &row);
  glGetIntegerv_(GL_PACK_SKIP_PIXELS, &skip_x);
  glGetIntegerv_(GL_PACK_SKIP_ROWS, &skip_y);
  if (!buffer) glGenBuffers_(1, &buffer);
  glBindBuffer_(GL_PIXEL_PACK_BUFFER, buffer);
  GLint size = 0; /* kept from picture to picture: a new one each time costs kernel time */
  glGetBufferParameteriv_(GL_PIXEL_PACK_BUFFER, GL_BUFFER_SIZE, &size);
  if (size != *w * *h * 4) glBufferData_(GL_PIXEL_PACK_BUFFER, (GLsizeiptr)*w * *h * 4, NULL, GL_STREAM_READ);
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, 0);
  glPixelStorei_(GL_PACK_ALIGNMENT, 4);
  glPixelStorei_(GL_PACK_ROW_LENGTH, 0);
  glPixelStorei_(GL_PACK_SKIP_PIXELS, 0);
  glPixelStorei_(GL_PACK_SKIP_ROWS, 0);
  glReadPixels_(0, sh - *h, *w, *h, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
  glPixelStorei_(GL_PACK_ALIGNMENT, align);
  glPixelStorei_(GL_PACK_ROW_LENGTH, row);
  glPixelStorei_(GL_PACK_SKIP_PIXELS, skip_x);
  glPixelStorei_(GL_PACK_SKIP_ROWS, skip_y);
  glBindFramebuffer_(GL_READ_FRAMEBUFFER, frm);
  glBindBuffer_(GL_PIXEL_PACK_BUFFER, pack);
  return 1;
}

static void live_give(int w, int h) {
  GLint pack;
  glGetIntegerv_(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
  glBindBuffer_(GL_PIXEL_PACK_BUFFER, buffer);
  size_t line = (size_t)w * 4;
  const char *in = glMapBufferRange_(GL_PIXEL_PACK_BUFFER, 0, line * h, GL_MAP_READ_BIT);
  if (in) {
    int seq = g_atomic_int_get(&live->seq) + 1;
    char *out = (char *)(live + 1) + (seq & 1) * line * h;
    for (int y = 0; y < h; y++) memcpy(out + y * line, in + (h - 1 - y) * line, line); /* OpenGL counts from below */
    glUnmapBuffer_(GL_PIXEL_PACK_BUFFER);
    g_atomic_int_set(&live->seq, seq);
    if (send(bar, "", 1, MSG_NOSIGNAL) < 0 && errno != EAGAIN && errno != EINTR) { /* the bar has gone */
      close(bar);
      bar = -1;
    }
  }
  glBindBuffer_(GL_PIXEL_PACK_BUFFER, pack);
}

/* the player's "this picture is finished" */
EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s) {
  static EGLBoolean (*real)(EGLDisplay, EGLSurface);
  int w, h;
  if (!real) real = (EGLBoolean(*)(EGLDisplay, EGLSurface))dlsym(RTLD_NEXT, "eglSwapBuffers");
  if (!real) return EGL_FALSE;
  int asked = live_ask(d, s, &w, &h);
  EGLBoolean ok = real(d, s);
  if (asked) live_give(w, h); /* the picture is on its way already, so this doesn't hold it up */
  return ok;
}
