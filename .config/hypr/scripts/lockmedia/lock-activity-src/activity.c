/* lock-activity: tells the lock screen whether someone is using the computer.
 *
 * Writes "shown" or "hidden" to $XDG_RUNTIME_DIR/lock-activity. Hyprland itself
 * says when the mouse, trackpad and keyboard have been quiet (ext-idle-notify);
 * this program never sees which keys are pressed.
 *
 * hyprlock starts it from a label command. It detaches at once, only one copy
 * runs, and it stops as soon as that hyprlock is gone. No file means "shown".
 */
#define _GNU_SOURCE
#include "ext-idle-notify-v1.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/syscall.h>
#include <unistd.h>

#define HIDE_AFTER_MS 5000 /* hide after this long without mouse or keys */
/* 1 = also send hyprlock SIGUSR2 (refresh now). hyprlock 0.9.8 can freeze when
 * that arrives at a bad moment, so widgets should check the file instead. */
#ifndef SEND_REFRESH
#define SEND_REFRESH 0
#endif

static struct wl_seat *seat;
static struct ext_idle_notifier_v1 *notifier;
static char state_path[256], temp_path[256], lock_path[256];
static int hyprlock = -1; /* pidfd */

static void set_state(const char *state, int refresh) {
  FILE *f = fopen(temp_path, "w");
  if (!f) return;
  fprintf(f, "%s\n", state);
  fclose(f);
  rename(temp_path, state_path);
  if (refresh && SEND_REFRESH) syscall(SYS_pidfd_send_signal, hyprlock, SIGUSR2, NULL, 0);
}

static void on_idle(void *d, struct ext_idle_notification_v1 *n) { set_state("hidden", 1); }
static void on_resume(void *d, struct ext_idle_notification_v1 *n) { set_state("shown", 1); }
static const struct ext_idle_notification_v1_listener idle_listener = {on_idle, on_resume};

static void on_global(void *d, struct wl_registry *r, uint32_t name, const char *iface, uint32_t ver) {
  if (!strcmp(iface, wl_seat_interface.name) && !seat)
    seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
  else if (!strcmp(iface, ext_idle_notifier_v1_interface.name))
    notifier = wl_registry_bind(r, name, &ext_idle_notifier_v1_interface, ver < 2 ? ver : 2);
}
static void on_global_remove(void *d, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener registry_listener = {on_global, on_global_remove};

/* the hyprlock that started us, looking up through any shells in between */
static pid_t find_hyprlock(void) {
  pid_t pid = getppid();
  while (pid > 1) {
    char path[64], name[32] = "", state;
    int parent = 0;
    snprintf(path, sizeof path, "/proc/%d/stat", pid);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int n = fscanf(f, "%*d (%31[^)]) %c %d", name, &state, &parent);
    fclose(f);
    if (n != 3) return 0;
    if (!strcmp(name, "hyprlock")) return pid;
    pid = parent;
  }
  return 0;
}

int main(void) {
  const char *run = getenv("XDG_RUNTIME_DIR");
  pid_t pid = find_hyprlock();
  if (!run || !pid) return 1;
  hyprlock = syscall(SYS_pidfd_open, pid, 0);
  if (hyprlock < 0) return 1;

  /* let go of everything hyprlock handed us: it waits for its pipe to close */
  if (fork() != 0) return 0;
  setsid();
  int null = open("/dev/null", O_RDWR);
  dup2(null, 0), dup2(null, 1), dup2(null, 2);
  hyprlock = dup2(hyprlock, 3);
  syscall(SYS_close_range, 4u, ~0u, 0);

  snprintf(state_path, sizeof state_path, "%s/lock-activity", run);
  snprintf(temp_path, sizeof temp_path, "%s/lock-activity.new", run);
  snprintf(lock_path, sizeof lock_path, "%s/lock-activity.lock", run);
  int lock = open(lock_path, O_CREAT | O_RDWR | O_CLOEXEC, 0600);
  if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) < 0) return 0; /* already running */

  set_state("shown", 0);
  struct wl_display *display = wl_display_connect(NULL);
  if (!display) goto done;
  wl_registry_add_listener(wl_display_get_registry(display), &registry_listener, NULL);
  wl_display_roundtrip(display);
  if (!seat || !notifier) goto done;
  /* version 2 can ignore "keep awake" requests, such as a playing video */
  struct ext_idle_notification_v1 *n =
      ext_idle_notifier_v1_get_version(notifier) >= 2
          ? ext_idle_notifier_v1_get_input_idle_notification(notifier, HIDE_AFTER_MS, seat)
          : ext_idle_notifier_v1_get_idle_notification(notifier, HIDE_AFTER_MS, seat);
  ext_idle_notification_v1_add_listener(n, &idle_listener, NULL);

  struct pollfd fds[2] = {{wl_display_get_fd(display), POLLIN, 0}, {hyprlock, POLLIN, 0}};
  for (;;) {
    wl_display_flush(display);
    if (poll(fds, 2, -1) < 0 && errno != EINTR) break;
    if (fds[1].revents) break; /* hyprlock is gone */
    if (fds[0].revents && wl_display_dispatch(display) < 0) break;
  }
done:
  unlink(state_path);
  return 0;
}
