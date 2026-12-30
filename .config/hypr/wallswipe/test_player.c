#include "player.h"
#include <glib/gstdio.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

/* The fake player writes its pid and folder to "log", then does what the
 * folder's name says, answering like slide.c: moves go to "log.moves". Its
 * child stands for the web player's helpers. */
static const char *FAKE =
    "#!/bin/bash\n"
    "while [ $# -gt 0 ]; do case $1 in --bg) bg=${2##*/};; esac; shift; done\n"
    "[[ $LD_PRELOAD == *libcef.so:* ]] && web=' cef'; unset LD_PRELOAD\n"
    "echo \"$$ $bg$web\" >> \"$FAKE_LOG\"\n"
    "[ $bg = crash ] && exit 1\n"
    "[ $bg = slow ] && sleep 2.5\n"
    "sleep 100 & [ $bg = deaf ] || printf h >&$LIVE_FD\n"
    "sleep 0.3; [ $bg = hang ] || [ $bg = deaf ] || printf d >&$LIVE_FD\n"
    "[ $bg = later ] && { sleep 0.3; exit 1; }\n"
    "while read -rN1 c <&$LIVE_FD; do echo \"$bg $c\" >> \"$FAKE_LOG.moves\"; printf k >&$LIVE_FD; done\n"
    "wait\n";

static char *dir, *live, *logf;
static char *movef;
static int covered, covers;
static void cover(gboolean on) { covered = on; covers += on; }

static gboolean quit(gpointer loop) { g_main_loop_quit(loop); return G_SOURCE_REMOVE; }
static void wait_ms(int ms) {
  GMainLoop *l = g_main_loop_new(NULL, FALSE);
  g_timeout_add(ms, quit, l);
  g_main_loop_run(l);
  g_main_loop_unref(l);
}
static char *still(const char *id, const char *what) {
  char *n = g_strconcat(id, ".args", NULL), *p = g_build_filename(live, n, NULL);
  char *t = g_strdup_printf("%s\n/x/%s\n", !strcmp(what, "web") ? "web" : !strcmp(what, "film") ? "video" : "scene", what);
  g_file_set_contents(p, t, -1, NULL);
  g_free(n); g_free(p); g_free(t);
  n = g_strconcat(id, ".png", NULL);
  p = g_build_filename(live, n, NULL);
  g_free(n);
  return p;
}
/* lines in the log; the last one's pid and folder */
static int starts(int *pid, char *what) {
  char *t = NULL;
  int n = 0;
  if (!g_file_get_contents(logf, &t, NULL, NULL)) return 0;
  char **l = g_strsplit(g_strchomp(t), "\n", -1);
  for (; l[n]; n++) if (!l[n + 1]) sscanf(l[n], "%d %31[^\n]", pid, what);
  g_strfreev(l);
  g_free(t);
  return n;
}
static int running(const char *what) { /* the pid of the one playing that folder, if it was started */
  char *t = NULL;
  int pid = 0;
  if (!g_file_get_contents(logf, &t, NULL, NULL)) return 0;
  char **l = g_strsplit(t, "\n", -1);
  for (int i = 0; l[i]; i++) { char *sp = strchr(l[i], ' '); if (sp && !strcmp(sp + 1, what)) pid = atoi(l[i]); }
  g_strfreev(l);
  g_free(t);
  return pid;
}
static char *moves(void) { /* since the last call */
  static char *t;
  g_free(t);
  t = NULL;
  if (!g_file_get_contents(movef, &t, NULL, NULL)) t = g_strdup("");
  g_unlink(movef);
  return g_strdelimit(t, "\n", ',');
}
static char state(int pid) { /* T = frozen, 0 = gone */
  char *p = g_strdup_printf("/proc/%d/stat", pid), *t = NULL, c = 0;
  if (g_file_get_contents(p, &t, NULL, NULL)) c = strrchr(t, ')')[2];
  g_free(p); g_free(t);
  return c == 'Z' ? 0 : c;
}
static void begin(void) {
  player_battery(FALSE); player_hold(FALSE); player_show(NULL); player_near(NULL, NULL); wait_ms(100);
  g_unlink(logf); g_unlink(movef); covers = 0;
  g_assert_false(covered);
}

static void test_play(void) {
  int pid = 0; char what[32] = "";
  begin();
  player_show(still("1", "one"));
  wait_ms(450);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_true(covered); /* not drawn yet */
  wait_ms(600);
  g_assert_false(covered);
  g_assert_cmpstr(what, ==, "one");
  player_show(still("1", "one")); /* the same: goes on */
  wait_ms(500);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_cmpint(kill(-pid, 0), ==, 0);
  g_assert_cmpstr(moves(), ==, "one S,");
  player_show("/home/x/normal.png");
  wait_ms(100);
  g_assert_cmpstr(moves(), ==, "one H,");
  player_near(NULL, NULL);
  wait_ms(100);
  g_assert_cmpint(kill(-pid, 0), ==, -1); /* helpers too */
}
static void test_quick(void) {
  int pid = 0; char what[32] = "";
  begin();
  for (int i = 0; i < 6; i++) { player_show(still(i % 2 ? "1" : "2", i % 2 ? "one" : "two")); wait_ms(100); }
  wait_ms(900);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_cmpstr(what, ==, "one");
  player_show(still("2", "two")); /* while playing, then while loading */
  wait_ms(450);
  player_show(still("3", "three"));
  int second = 0;
  starts(&second, what);
  wait_ms(1000);
  g_assert_cmpint(state(pid), ==, 'T'); /* loaded already: kept until player_near() */
  g_assert_cmpint(state(second), ==, 0);
  player_near(NULL, NULL);
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 0);
  g_assert_cmpint(starts(&pid, what), ==, 3);
  g_assert_cmpint(state(pid), !=, 0);
}
static void test_fail(void) {
  int pid = 0; char what[32] = "";
  begin();
  player_show(still("4", "crash"));
  wait_ms(1500);
  g_assert_false(covered);
  g_assert_cmpint(starts(&pid, what), ==, 1); /* no endless retrying */
  player_battery(TRUE); player_battery(FALSE);
  wait_ms(500);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  player_show(still("5", "later")); /* dies while playing */
  wait_ms(1500);
  g_assert_false(covered);
  g_assert_cmpint(starts(&pid, what), ==, 2);
  player_show("/x/live-gone/77.png"); /* nothing known about it */
  char *p = g_build_filename(live, "78.png", NULL);
  player_show(p);
  wait_ms(500);
  g_assert_cmpint(starts(&pid, what), ==, 2);
  g_assert_false(covered);
}
static void test_battery(void) {
  int pid = 0; char what[32] = "";
  begin();
  player_battery(TRUE);
  player_show(still("7", "film"));
  wait_ms(700);
  g_assert_cmpint(starts(&pid, what), ==, 0); /* the still is enough */
  g_assert_cmpint(covers, ==, 0);
  player_battery(FALSE);
  wait_ms(450);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  player_battery(TRUE); /* unplugged while loading: draws first, then freezes */
  wait_ms(700);
  g_assert_false(covered);
  g_assert_cmpint(state(pid), ==, 'T');
  player_hold(TRUE); player_hold(FALSE); /* a cancelled swipe doesn't wake it */
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'T');
  player_battery(FALSE);
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'S');
  player_hold(TRUE);
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'T');
  player_show(NULL); player_near(NULL, NULL); /* frozen ones stop too */
  wait_ms(200);
  g_assert_cmpint(state(pid), ==, 0);
}
static void test_battery_scene(void) { /* light enough to go on */
  int pid = 0; char what[32] = "";
  begin();
  player_battery(TRUE);
  player_show(still("1", "one"));
  wait_ms(1100);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_false(covered);
  g_assert_cmpint(state(pid), ==, 'S');
  player_battery(FALSE); player_battery(TRUE);
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'S');
  player_hold(TRUE); /* a swipe still freezes it */
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'T');
  player_hold(FALSE);
  wait_ms(60);
  g_assert_cmpint(state(pid), ==, 'S');
  player_show(still("7", "film")); /* on to a video: only its still */
  player_near(NULL, NULL);
  wait_ms(700);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_cmpint(state(pid), ==, 0);
  player_battery(FALSE); /* plugged in: it plays */
  wait_ms(500);
  g_assert_cmpint(starts(&pid, what), ==, 2);
  g_assert_cmpstr(what, ==, "film");
}
static void test_near(void) { /* the neighbours wait, loaded and frozen */
  int pid = 0; char what[32] = "";
  begin();
  char *one = still("1", "one"), *two = still("2", "two"), *three = still("3", "three"), *four = still("8", "four");
  player_show(two);
  player_near(three, one);
  wait_ms(350);
  g_assert_cmpint(starts(&pid, what), ==, 1); /* the one to see comes first */
  wait_ms(1300);
  g_assert_cmpint(starts(&pid, what), ==, 3);
  g_assert_cmpstr(moves(), ==, "two S,");
  int p1 = running("one"), p2 = running("two"), p3 = running("three");
  g_assert_cmpint(state(p1), ==, 'T');
  g_assert_cmpint(state(p2), ==, 'S');
  g_assert_cmpint(state(p3), ==, 'T');
  covers = 0;
  gint64 t = g_get_monotonic_time();
  player_show(three);
  while (!player_visible() && g_get_monotonic_time() - t < G_USEC_PER_SEC) g_main_context_iteration(NULL, TRUE);
  g_assert_cmpint(g_get_monotonic_time() - t, <, 50000);
  g_assert_cmpint(covers, ==, 0); /* nothing to hide */
  wait_ms(60);
  char *m = moves();
  g_assert_true(strstr(m, "three S,") && strstr(m, "two H,"));
  g_assert_cmpint(state(p2), ==, 'T');
  g_assert_cmpint(state(p3), ==, 'S');
  player_near(four, two); /* the far one goes, the old one stays for the way back */
  wait_ms(700);
  g_assert_cmpint(state(p1), ==, 0);
  g_assert_cmpint(state(p2), ==, 'T');
  g_assert_cmpint(state(running("four")), ==, 'T');
  g_assert_cmpint(starts(&pid, what), ==, 4);
}
static void test_near_odd(void) {
  int pid = 0; char what[32] = "";
  begin();
  player_battery(TRUE); /* no videos then; they load when plugged in */
  player_show("/home/x/normal.png");
  player_near(still("7", "film"), still("1", "one"));
  wait_ms(700);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_cmpstr(what, ==, "one");
  g_assert_cmpint(covers, ==, 0);
  player_battery(FALSE);
  wait_ms(600);
  g_assert_cmpint(state(running("film")), ==, 'T');
  g_assert_cmpstr(moves(), ==, "");
  player_near(still("4", "crash"), still("2", "two")); /* a bad one doesn't stop the other, nor is tried again */
  wait_ms(800);
  g_assert_cmpint(state(running("two")), ==, 'T');
  int n = starts(&pid, what);
  player_near(still("4", "crash"), still("2", "two"));
  wait_ms(300);
  g_assert_cmpint(starts(&pid, what), ==, n);
  player_hold(TRUE); /* loading waits for a swipe to end */
  player_near(still("3", "three"), NULL);
  wait_ms(300);
  g_assert_cmpint(starts(&pid, what), ==, n);
  player_hold(FALSE);
  wait_ms(100);
  g_assert_cmpint(starts(&pid, what), ==, n + 1);
  player_show(still("3", "three")); /* wanted while still loading: not started twice */
  g_assert_true(covered);
  wait_ms(600);
  g_assert_cmpint(starts(&pid, what), ==, n + 1);
  g_assert_true(player_visible());
  g_assert_false(covered);
}
static void test_breathe(void) { /* frozen ones wake for a moment, to read their mail */
  begin();
  player_show(still("1", "one"));
  player_near(still("2", "two"), NULL);
  wait_ms(1300);
  int p1 = running("one"), p2 = running("two");
  g_assert_cmpint(state(p1), ==, 'S');
  g_assert_cmpint(state(p2), ==, 'T');
  player_breathe(NULL);
  wait_ms(40);
  g_assert_cmpint(state(p2), ==, 'S');
  wait_ms(150);
  g_assert_cmpint(state(p1), ==, 'S');
  g_assert_cmpint(state(p2), ==, 'T');
  g_assert_cmpstr(moves(), ==, "one S,"); /* it stays where it is */
}
static void test_deaf(void) { /* a player that can't be hidden is never loaded early */
  int pid = 0; char what[32] = "";
  begin();
  player_near(still("9", "deaf"), still("1", "one"));
  wait_ms(3500);
  g_assert_cmpint(state(running("deaf")), ==, 0);
  g_assert_cmpint(starts(&pid, what), ==, 1);
}
static void test_slow(void) { /* web pages can take seconds to answer; others have shown it works */
  begin();
  player_show(still("1", "one"));
  player_near(still("10", "slow"), still("2", "two"));
  wait_ms(4200);
  g_assert_cmpint(state(running("slow")), ==, 'T');
  g_assert_cmpint(state(running("two")), ==, 'T');
}
static void test_web(void) {
  int pid = 0; char what[32] = "";
  begin();
  player_show(still("6", "web"));
  wait_ms(1500);
  g_assert_cmpint(starts(&pid, what), ==, 1);
  g_assert_cmpstr(what, ==, "web cef");
  g_assert_true(covered); /* pages need longer than their first frames */
  wait_ms(2300);
  g_assert_false(covered);
  /* swiping back and forth for long: no other player gets (and empties) its folder */
  char *env = NULL, *path = g_strdup_printf("/proc/%d/environ", pid), *mine = NULL;
  gsize n = 0;
  g_file_get_contents(path, &env, &n, NULL);
  for (gsize i = 0; i < n; i += strlen(env + i) + 1) if (g_str_has_prefix(env + i, "TMPDIR=")) mine = env + i + 7;
  g_assert_nonnull(mine);
  char *file = g_build_filename(mine, "file", NULL);
  g_file_set_contents(file, "x", 1, NULL);
  for (int i = 0; i < 9; i++) { player_near(still(i % 2 ? "2" : "3", i % 2 ? "two" : "three"), NULL); wait_ms(60); }
  g_assert_true(g_file_test(file, G_FILE_TEST_EXISTS));
}

int main(int argc, char **argv) {
  g_test_init(&argc, &argv, NULL);
  dir = g_dir_make_tmp("wallswipe-XXXXXX", NULL);
  live = g_build_filename(dir, "live", NULL);
  g_mkdir(live, 0755);
  logf = g_build_filename(dir, "log", NULL);
  char *fake = g_build_filename(dir, "linux-wallpaperengine", NULL);
  g_file_set_contents(fake, FAKE, -1, NULL);
  g_chmod(fake, 0755);
  g_setenv("PATH", g_strconcat(dir, ":", g_getenv("PATH"), NULL), TRUE);
  g_setenv("FAKE_LOG", logf, TRUE);
  movef = g_strconcat(logf, ".moves", NULL);
  player_init(live, g_build_filename(dir, "tmp", NULL), "/x/slide.so", 768, cover);
  g_test_add_func("/play", test_play);
  g_test_add_func("/quick", test_quick);
  g_test_add_func("/fail", test_fail);
  g_test_add_func("/battery", test_battery);
  g_test_add_func("/scene", test_battery_scene);
  g_test_add_func("/near", test_near);
  g_test_add_func("/odd", test_near_odd);
  g_test_add_func("/breathe", test_breathe);
  g_test_add_func("/deaf", test_deaf);
  g_test_add_func("/slow", test_slow);
  g_test_add_func("/web", test_web);
  int r = g_test_run();
  player_show(NULL);
  player_near(NULL, NULL);
  return r;
}
