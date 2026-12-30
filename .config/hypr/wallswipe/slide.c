/* Loaded into linux-wallpaperengine (LD_PRELOAD) by player.c.
 *
 * Starting a wallpaper takes a second or more, so player.c starts the next and
 * the previous one early. The player can't be told to stay hidden; this parks
 * its layer just below the screen and moves it when player.c says so on the
 * socket LIVE_FD: "S" show, "H" hide. Answers: "h" once there is a layer that
 * obeys, "d" when it has drawn a few pictures, "k" when a move was sent.
 */
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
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
