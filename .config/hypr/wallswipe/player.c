#include "player.h"
#include <errno.h>
#include <glib-unix.h>
#include <glib/gstdio.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <unistd.h>

#define SETTLE   150  /* ms: several quick swipes start only the last one */
#define WEB_MORE 2500 /* ms: a page is still empty at its first pictures */
#define PATIENCE 20   /* s: then show it anyway */
#ifndef DEAF
#define DEAF     10   /* s: slide.c usually answers in half a second, in web pages in a few */
#endif
#define BREATH   100  /* ms: enough to read what the desktop has sent */
#define SPARE    1500 /* MB that must be free to load a neighbour */
#define CEF      "/opt/linux-wallpaperengine/libcef.so" /* first, or web wallpapers crash */

typedef struct {
  char *still;
  GPid pid;       /* also its process group; 0 = it failed */
  int fd;         /* to slide.c, which hides and shows it */
  guint io, wait;
  gboolean web, scene;
  gboolean obeys; /* slide.c is there */
  gboolean drawn, shown;
  int moving;     /* hides and shows under way; it can't be frozen then */
  int slot;       /* its folder() */
} Play;

static struct {
  char *live, *assets, *tmp, *slide, *height; /* live: library.py's folder; assets: its repaired effects */
  void (*cover)(gboolean);
  char *want, *near[2]; /* stills: the one to see, and its neighbours */
  GPtrArray *all;       /* Play */
  gboolean covering, held, battery;
  gboolean trusted, blind; /* slide.c has worked, or doesn't */
  guint delay;
} P;

static void next(void);

static void cover(gboolean on) {
  if (P.covering == on) return;
  P.covering = on;
  P.cover(on);
}

static void drop(guint *source) {
  if (*source) g_source_remove(*source);
  *source = 0;
}

static Play *find(const char *still) {
  for (guint i = 0; still && i < P.all->len; i++)
    if (!strcmp(((Play *)P.all->pdata[i])->still, still)) return P.all->pdata[i];
  return NULL;
}

static gboolean wanted(Play *p) { return !g_strcmp0(p->still, P.want); }

static void quiet(Play *p) { /* nothing more to hear from it */
  drop(&p->io);
  drop(&p->wait);
  if (p->fd >= 0) close(p->fd);
  p->fd = -1;
}

static void stop(Play *p) {
  if (p->pid) kill(-p->pid, SIGKILL); /* it has nothing to save, and a frozen one hears nothing else */
  quiet(p);
  g_ptr_array_remove_fast(P.all, p);
  g_free(p->still);
  g_free(p);
}

/* videos and web pages rest on battery; scenes hardly cost anything */
static gboolean resting(gboolean scene) { return P.battery && !scene; }

/* show or hide it, freeze it or let it go on */
static void apply(Play *p) {
  if (!p->pid || !p->drawn) return;
  gboolean see = wanted(p);
  if (p->obeys && see != p->shown) {
    kill(-p->pid, SIGCONT);
    if (send(p->fd, see ? "S" : "H", 1, MSG_NOSIGNAL | MSG_DONTWAIT) == 1) p->moving++;
  }
  p->shown = see;
  gboolean go = p->moving || (see && !P.held && !resting(p->scene));
  kill(-p->pid, go ? SIGCONT : SIGSTOP);
}

static void apply_all(void) {
  for (guint i = 0; i < P.all->len; i++) apply(P.all->pdata[i]);
}

gboolean player_visible(void) {
  Play *p = find(P.want);
  return p && p->pid && p->shown && !p->moving;
}

static void seen(void) { /* the one to see is on screen */
  P.covering = FALSE;
  P.cover(FALSE);
}

static gboolean drawn(gpointer data) {
  Play *p = data;
  p->wait = 0;
  p->drawn = TRUE;
  apply(p);
  if (wanted(p) && !p->moving) seen();
  next();
  return G_SOURCE_REMOVE;
}

static gboolean deaf(gpointer data) { /* it can't be hidden: only play the current one, as it comes */
  Play *p = data;
  p->wait = 0;
  if (P.trusted) { /* only slow */
    p->wait = g_timeout_add_seconds(PATIENCE, drawn, p);
    return G_SOURCE_REMOVE;
  }
  P.blind = TRUE;
  g_message("the player doesn't hide; no wallpapers are loaded early");
  if (wanted(p)) p->wait = g_timeout_add_seconds(PATIENCE - DEAF, drawn, p);
  else stop(p);
  return G_SOURCE_REMOVE;
}

static gboolean heard(gint fd, GIOCondition cond, gpointer data) {
  Play *p = data;
  char c;
  ssize_t n = recv(fd, &c, 1, MSG_DONTWAIT);
  if (n < 0 && (errno == EAGAIN || errno == EINTR)) return G_SOURCE_CONTINUE;
  if (n < 1) {
    p->io = 0;
    return G_SOURCE_REMOVE; /* ended() follows */
  }
  if (c == 'h') {
    p->obeys = P.trusted = TRUE;
    drop(&p->wait);
    p->wait = g_timeout_add_seconds(PATIENCE, drawn, p);
  } else if (c == 'd' && !p->drawn) {
    drop(&p->wait);
    if (p->web) p->wait = g_timeout_add(WEB_MORE, drawn, p);
    else drawn(p);
  } else if (c == 'k') {
    p->moving--;
    apply(p);
    if (player_visible() && wanted(p)) seen();
  }
  return G_SOURCE_CONTINUE;
}

static void ended(GPid pid, int status, gpointer unused) {
  g_spawn_close_pid(pid);
  for (guint i = 0; i < P.all->len; i++) {
    Play *p = P.all->pdata[i];
    if (p->pid != pid) continue; /* else one we stopped */
    kill(-pid, SIGKILL);         /* its helpers */
    g_message("%s stopped by itself; its still stays", p->still);
    p->pid = 0; /* remembered, so it isn't tried over and over */
    quiet(p);
    if (wanted(p)) cover(FALSE);
    next();
    return;
  }
}

static void child(gpointer unused) {
  setpgid(0, 0);
  prctl(PR_SET_PDEATHSIG, SIGKILL); /* never outlive wallswipe */
}

static void empty(const char *path) { /* the web player leaves its folders behind */
  GDir *d = g_dir_open(path, 0, NULL);
  const char *name;
  while (d && (name = g_dir_read_name(d))) {
    char *p = g_build_filename(path, name, NULL);
    if (g_file_test(p, G_FILE_TEST_IS_DIR) && !g_file_test(p, G_FILE_TEST_IS_SYMLINK)) empty(p);
    g_remove(p);
    g_free(p);
  }
  if (d) g_dir_close(d);
}

static char *screen(void) {
  char *text = NULL, *name = NULL, *argv[] = {"hyprctl", "monitors", NULL};
  if (g_spawn_sync(NULL, argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL, &text, NULL, NULL, NULL) &&
      g_str_has_prefix(text, "Monitor "))
    name = g_strndup(text + 8, strcspn(text + 8, " "));
  g_free(text);
  return name ? name : g_strdup("eDP-1");
}

/* what library.py wrote about it: kind, arguments, folder */
static char **about(const char *still) {
  char *file = g_strndup(still, strlen(still) - 4), *path = g_strconcat(file, ".args", NULL), *text = NULL, **line = NULL;
  if (g_file_get_contents(path, &text, NULL, NULL)) line = g_strsplit(g_strchomp(text), "\n", -1);
  if (line && g_strv_length(line) < 2) g_clear_pointer(&line, g_strfreev);
  g_free(text);
  g_free(path);
  g_free(file);
  return line;
}

static gboolean taken(int n) {
  for (guint i = 0; i < P.all->len; i++) {
    Play *p = P.all->pdata[i];
    if (p->pid && p->slot == n) return TRUE;
  }
  return FALSE;
}

static char *folder(int *slot) { /* an empty one that no other player uses */
  static int n;
  char name[8];
  do n = (n + 1) % 8;
  while (taken(n));
  g_snprintf(name, sizeof name, "%d", *slot = n);
  char *path = g_build_filename(P.tmp, name, NULL);
  g_mkdir_with_parents(path, 0700);
  empty(path);
  return path;
}

/* FALSE: there is nothing to start, or not now */
static gboolean start(const char *still) {
  char **line = about(still);
  gboolean scene = line && !strcmp(line[0], "scene");
  if (!line || resting(scene)) { /* player_battery() starts it later */
    g_strfreev(line);
    return FALSE;
  }
  Play *p = g_new0(Play, 1);
  p->still = g_strdup(still);
  p->scene = scene;
  p->web = !strcmp(line[0], "web");
  p->fd = -1;
  g_ptr_array_add(P.all, p);

  char *at = screen(), *tmp = folder(&p->slot);
  int n = g_strv_length(line), ends[2] = {-1, -1}, there = 3;
  GPtrArray *a = g_ptr_array_new();
  char *fixed[] = {"linux-wallpaperengine", "--silent", "--no-audio-processing", "--fps", "30", "--layer", "bottom",
                   "--disable-mouse", "--scaling", "fill", NULL};
  for (int i = 0; fixed[i]; i++) g_ptr_array_add(a, fixed[i]);
  if (g_file_test(P.assets, G_FILE_TEST_IS_DIR)) {
    g_ptr_array_add(a, "--assets-dir");
    g_ptr_array_add(a, P.assets);
  }
  for (int i = 1; i < n - 1; i++) g_ptr_array_add(a, line[i]);
  char *last[] = {"--screen-root", at, "--bg", line[n - 1], NULL};
  for (int i = 0; i < 5; i++) g_ptr_array_add(a, last[i]);

  char *load = p->web ? g_strconcat(CEF, ":", P.slide, NULL) : g_strdup(P.slide);
  char **env = g_environ_setenv(g_get_environ(), "TMPDIR", tmp, TRUE);
  env = g_environ_setenv(env, "LD_PRELOAD", load, TRUE);
  env = g_environ_setenv(env, "LIVE_FD", "3", TRUE);
  env = g_environ_setenv(env, "LIVE_HEIGHT", P.height, TRUE);
  GError *err = NULL;
  if (!socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) &&
      g_spawn_async_with_pipes_and_fds(NULL, (const char *const *)a->pdata, (const char *const *)env,
                                       G_SPAWN_SEARCH_PATH | G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDOUT_TO_DEV_NULL |
                                           G_SPAWN_STDERR_TO_DEV_NULL,
                                       child, NULL, -1, -1, -1, &ends[1], &there, 1, &p->pid, NULL, NULL, NULL, &err)) {
    p->fd = ends[0];
    p->io = g_unix_fd_add(p->fd, G_IO_IN | G_IO_HUP, heard, p);
    p->wait = g_timeout_add_seconds(DEAF, deaf, p);
    g_child_watch_add(p->pid, ended, NULL);
  } else {
    p->pid = 0;
    if (ends[0] >= 0) close(ends[0]);
    g_message("no live wallpaper: %s", err ? err->message : g_strerror(errno));
    g_clear_error(&err);
  }
  if (ends[1] >= 0) close(ends[1]);
  g_strfreev(env);
  g_free(load);
  g_ptr_array_unref(a);
  g_strfreev(line);
  g_free(tmp);
  g_free(at);
  return p->pid != 0;
}

static gboolean room(void) { /* is there memory to spare? */
  FILE *f = fopen("/proc/meminfo", "r");
  char line[128];
  long kb = -1;
  while (f && kb < 0 && fgets(line, sizeof line, f)) sscanf(line, "MemAvailable: %ld", &kb);
  if (f) fclose(f);
  return kb < 0 || kb / 1024 >= SPARE;
}

/* load what is missing, one at a time, the one to see first */
static void next(void) {
  if (P.delay) return;
  for (guint i = 0; i < P.all->len; i++) {
    Play *p = P.all->pdata[i];
    if (p->pid && !p->drawn) return;
  }
  if (P.want && !find(P.want) && start(P.want)) {
    cover(TRUE);
    return;
  }
  if (P.held || P.blind || !room()) return;
  for (int i = 0; i < 2; i++)
    if (P.near[i] && !find(P.near[i]) && start(P.near[i])) return;
}

static gboolean settled(gpointer unused) {
  P.delay = 0;
  next();
  return G_SOURCE_REMOVE;
}

static void later(void) {
  drop(&P.delay);
  P.delay = g_timeout_add(SETTLE, settled, NULL);
}

static char *ours(const char *still) { /* a copy, or NULL if it isn't one of library.py's */
  if (!still || !g_str_has_suffix(still, ".png")) return NULL;
  char *dir = g_path_get_dirname(still);
  gboolean yes = !strcmp(dir, P.live);
  g_free(dir);
  return yes ? g_strdup(still) : NULL;
}

void player_show(const char *still) {
  char *want = ours(still);
  if (!g_strcmp0(want, P.want)) {
    g_free(want);
    return;
  }
  g_free(P.want);
  P.want = want;
  for (guint i = P.all->len; i-- > 0;) { /* anything else that is loading would only slow it down */
    Play *p = P.all->pdata[i];
    if (p->pid && !p->drawn && !wanted(p)) stop(p);
  }
  apply_all();
  Play *p = find(want);
  cover(p && p->pid && !p->drawn);
  later();
}

void player_near(const char *next_, const char *prev) {
  for (int i = 0; i < 2; i++) {
    g_free(P.near[i]);
    P.near[i] = ours(i ? prev : next_);
  }
  for (guint i = P.all->len; i-- > 0;) {
    Play *p = P.all->pdata[i];
    if (!wanted(p) && g_strcmp0(p->still, P.near[0]) && g_strcmp0(p->still, P.near[1])) stop(p);
  }
  next();
}

void player_hold(gboolean on) {
  P.held = on;
  apply_all();
  if (!on) next();
}

static gboolean breathed(gpointer unused) {
  apply_all();
  return G_SOURCE_REMOVE;
}

gboolean player_breathe(gpointer unused) {
  gboolean any = FALSE;
  for (guint i = 0; i < P.all->len; i++) {
    Play *p = P.all->pdata[i];
    if (p->pid && !kill(-p->pid, SIGCONT)) any = TRUE;
  }
  if (any) g_timeout_add(BREATH, breathed, NULL);
  return G_SOURCE_CONTINUE;
}

void player_battery(gboolean on) {
  P.battery = on;
  apply_all();
  if (!on) later();
}

void player_init(const char *live, const char *tmp, const char *slide, int height, void (*cover)(gboolean)) {
  P.live = g_strdup(live);
  char *up = g_path_get_dirname(live);
  P.assets = g_build_filename(up, "assets", NULL);
  g_free(up);
  P.tmp = g_strdup(tmp);
  P.slide = g_strdup(slide);
  P.height = g_strdup_printf("%d", height);
  P.cover = cover;
  P.all = g_ptr_array_new();
  g_mkdir_with_parents(P.tmp, 0700);
}
