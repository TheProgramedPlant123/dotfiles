#include "motion.h"
#include "order.h"
#include <glib/gstdio.h>
#include <math.h>
#include <string.h>

static char *put(const char *dir, const char *name, const char *text) {
  char *p = g_build_filename(dir, name, NULL);
  g_assert_true(g_file_set_contents(p, text, -1, NULL));
  return p;
}

static void test_order(void) {
  char *dir = g_dir_make_tmp("wallswipe-XXXXXX", NULL);
  char *tele = put(dir, "telephone lines.jpg", "t");
  char *scorn = put(dir, "SCORN.jpg", "same");
  char *red = put(dir, "red sun.png", "same"); /* same bytes as SCORN */
  put(dir, "notes.txt", "x");
  put(dir, ".hidden.png", "x");
  GPtrArray *l = order_list(dir);
  g_assert_cmpint(l->len, ==, 3);
  g_assert_cmpstr(l->pdata[0], ==, red);
  g_assert_cmpstr(l->pdata[1], ==, scorn);
  g_assert_cmpstr(l->pdata[2], ==, tele);

  char *wall = g_build_filename(dir, "wall", NULL);
  g_file_set_contents(wall, "t", -1, NULL);
  g_assert_cmpint(order_find(l, wall, NULL), ==, 2);
  g_assert_cmpint(order_find(l, wall, red), ==, 2); /* an outdated hint loses */
  g_file_set_contents(wall, "same", -1, NULL);
  g_assert_cmpint(order_find(l, wall, NULL), ==, 0);
  g_assert_cmpint(order_find(l, wall, scorn), ==, 1); /* identical files don't stick */
  g_file_set_contents(wall, "gone", -1, NULL);
  g_assert_cmpint(order_find(l, wall, red), ==, -1);
  g_assert_cmpint(order_list("/nonexistent")->len, ==, 0);

  g_assert_cmpint(order_step(3, 0, 1), ==, 1);
  g_assert_cmpint(order_step(3, 2, 1), ==, 0);
  g_assert_cmpint(order_step(3, 0, -1), ==, 2);
  g_assert_cmpint(order_step(3, -1, 1), ==, 0);
  g_assert_cmpint(order_step(3, -1, -1), ==, 2);
  g_assert_cmpint(order_step(0, -1, 1), ==, -1);
}


static void test_order_all(void) {
  char *dir = g_dir_make_tmp("wallswipe-XXXXXX", NULL), *live = g_dir_make_tmp("wallswipe-XXXXXX", NULL);
  char *b = put(dir, "b.jpg", "b"), *a = put(dir, "A.jpg", "a");
  char *none = g_build_filename(live, "nothing", NULL);
  g_assert_cmpint(order_all(none, dir)->len, ==, 2);
  char *zebra = put(live, "20.png", "z"), *yak = put(live, "10.png", "y");
  put(live, "list", "20\tapple zebra\n30\tno picture yet\n10\tyak\nbroken line\n../x\ty\n");
  GPtrArray *l = order_all(live, dir);
  g_assert_cmpint(l->len, ==, 4);
  g_assert_cmpstr(l->pdata[0], ==, zebra);
  g_assert_cmpstr(l->pdata[1], ==, yak);
  g_assert_cmpstr(l->pdata[2], ==, a);
  g_assert_cmpstr(l->pdata[3], ==, b);
  g_assert_cmpint(order_step(l->len, 1, 1), ==, 2);  /* last live -> first normal */
  g_assert_cmpint(order_step(l->len, 3, 1), ==, 0);  /* last normal -> first live */
}
/* drag to p (up if positive) at an even speed, then let go */
static Motion swipe(double p, double seconds) {
  Motion m = {0};
  motion_begin(&m);
  int n = MAX(1, (int)(seconds * 100));
  for (int i = 0; i <= n; i++) motion_drag(&m, i ? -p * TRAVEL / n : 0, 1000 + i * 10);
  return m;
}

static void test_motion(void) {
  Motion m = swipe(0.5, 1);
  g_assert_cmpfloat_with_epsilon(m.p, 0.5, 1e-6);
  g_assert_cmpint(m.dir, ==, 1);
  m = swipe(-0.5, 1);
  g_assert_cmpfloat_with_epsilon(m.p, 0.5, 1e-6);
  g_assert_cmpint(m.dir, ==, -1);
  m = swipe(3, 1);
  g_assert_cmpfloat(m.p, ==, 1);

  m = swipe(0.2, 1), motion_release(&m, 2010);
  g_assert_cmpfloat(m.target, ==, 0);
  m = swipe(0.4, 1), motion_release(&m, 2010);
  g_assert_cmpfloat(m.target, ==, 1);
  m = swipe(0.15, 0.08), motion_release(&m, 1090); /* flick */
  g_assert_cmpfloat(m.target, ==, 1);
  m = swipe(0.15, 0.08), motion_release(&m, 1600); /* fast, then held still */
  g_assert_cmpfloat(m.target, ==, 0);

  /* far enough, but flicked back the other way: cancel */
  m = swipe(0.6, 1);
  for (int i = 1; i <= 8; i++) motion_drag(&m, 0.02 * TRAVEL, 2000 + i * 10);
  motion_release(&m, 2090);
  g_assert_cmpfloat(m.target, ==, 0);

  /* back past the start: the other neighbour */
  m = swipe(0.1, 0.5);
  motion_drag(&m, 0.3 * TRAVEL, 1600);
  g_assert_cmpint(m.dir, ==, -1);
  g_assert_cmpfloat_with_epsilon(m.p, 0.2, 1e-6);

  /* the glide ends exactly on its target, soon, and never leaves 0..1 */
  for (int i = 0; i < 2; i++) {
    m = swipe(i ? 0.4 : 0.3, 1), motion_release(&m, 2010);
    double t = 0;
    while (motion_step(&m, 1.0 / 60) && t < 5) {
      t += 1.0 / 60;
      g_assert_true(m.p >= 0 && m.p <= 1);
    }
    g_assert_cmpfloat(m.p, ==, i);
    g_assert_cmpfloat(t, <, 0.7);
    g_assert_false(m.moving);
  }
}

int main(int argc, char **argv) {
  g_test_init(&argc, &argv, NULL);
  g_test_add_func("/order", test_order);
  g_test_add_func("/order_all", test_order_all);
  g_test_add_func("/motion", test_motion);
  return g_test_run();
}
