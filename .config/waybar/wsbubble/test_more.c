/* Run: make test. Uses real widgets, but never shows a window. */
#include "more.h"
#include <stdio.h>
#include <string.h>

static int bad;
#define CHECK(what, ok) do { if (!(ok)) { bad++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)

typedef struct { GtkWidget *top, *right, *tray, *next; More *m; int changes; } Bar;

static void changed(void *data) { ((Bar *)data)->changes++; }
static void settle(Bar *b) { /* lay out, as GTK does before each frame */
  for (int i = 0; i < 3; i++) {
    GtkWidget *box = gtk_bin_get_child(GTK_BIN(b->top));
    GtkRequisition size;
    gtk_widget_get_preferred_size(box, NULL, &size);
    gtk_widget_size_allocate(box, &(GtkAllocation){0, 0, size.width, size.height});
    while (gtk_events_pending()) gtk_main_iteration();
  }
}

/* the same widgets as Waybar: window > box > modules-right > event box > #tray */
static gboolean from_the_right; /* how Waybar fills the right side */
static void put(GtkWidget *group, GtkWidget *w) {
  if (from_the_right) gtk_box_pack_end(GTK_BOX(group), w, FALSE, FALSE, 0);
  else gtk_box_pack_start(GTK_BOX(group), w, FALSE, FALSE, 0);
}

static Bar bar_new(void) {
  Bar b = {gtk_window_new(GTK_WINDOW_TOPLEVEL)};
  GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0), *module = gtk_event_box_new();
  b.right = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
  b.tray = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 15);
  gtk_widget_set_name(b.tray, "tray");
  gtk_container_add(GTK_CONTAINER(b.top), box);
  gtk_container_add(GTK_CONTAINER(box), b.right);
  b.next = gtk_label_new("bluetooth"); /* to the right of the tray */
  if (from_the_right) put(b.right, gtk_label_new("power"));
  put(b.right, from_the_right ? b.next : module);
  put(b.right, from_the_right ? module : b.next);
  gtk_container_add(GTK_CONTAINER(module), b.tray);
  gtk_widget_show_all(box);
  return b;
}

static GtkWidget *app(Bar *b, const char *name) {
  GtkWidget *w = gtk_event_box_new();
  gtk_widget_set_name(w, name);
  gtk_widget_show(w);
  gtk_box_pack_start(GTK_BOX(b->tray), w, FALSE, FALSE, 0);
  settle(b);
  return w;
}

static char text[200];
static const char *names(GtkWidget *box) { /* the visible ones */
  GList *all = gtk_container_get_children(GTK_CONTAINER(box));
  *text = 0;
  for (GList *i = all; i; i = i->next)
    if (gtk_widget_get_visible(i->data)) strcat(text, gtk_widget_get_name(i->data));
  g_list_free(all);
  return text;
}
#define IS(box, want) (!strcmp(names(box), want))

static GtkWidget *dots(Bar *b) {
  GList *all = gtk_container_get_children(GTK_CONTAINER(b->right));
  GtkWidget *w = g_list_nth_data(all, 0); /* left of the tray */
  g_list_free(all);
  return w;
}

int main(int argc, char **argv) {
  if (!gtk_init_check(&argc, &argv)) { printf("no screen to test on\n"); return 1; }
  CHECK("icons per row", more_cols(1) == 1 && more_cols(5) == 5 && more_cols(6) == 5 && more_cols(10) == 5 && more_cols(11) == 6);

  double x, w, h;
  Bar b = bar_new();
  b.m = more_new(b.top, 36, changed, &b);
  GtkWidget *A = app(&b, "A"), *B = app(&b, "B"), *C = app(&b, "C");
  CHECK("three apps: all on the bar", IS(b.tray, "ABC"));
  CHECK("three apps: no dots", !gtk_widget_get_visible(dots(&b)));
  more_toggle(b.m);
  CHECK("three apps: nothing to open", !more_drop(b.m, &x, &w, &h));

  GtkWidget *D = app(&b, "D");
  GtkWidget *drop = gtk_widget_get_parent(D);
  CHECK("fourth app goes below", IS(b.tray, "ABC") && drop != b.tray && IS(drop, "D"));
  CHECK("four apps: dots", gtk_widget_get_visible(dots(&b)));
  CHECK("closed until you click", !more_drop(b.m, &x, &w, &h));
  GtkWidget *E = app(&b, "E");
  CHECK("fifth after the fourth", IS(drop, "DE"));

  b.changes = 0;
  more_toggle(b.m);
  CHECK("a click opens it", more_drop(b.m, &x, &w, &h) && w > 2 * 20 && h > 20 && h <= MORE_ROOM);
  CHECK("the glass is told", b.changes > 0);
  more_toggle(b.m);
  CHECK("another click closes it", !more_drop(b.m, &x, &w, &h));

  gtk_widget_destroy(B);
  settle(&b);
  CHECK("one on the bar quits: the next moves up", IS(b.tray, "ACD") && IS(drop, "E"));

  more_toggle(b.m);
  gtk_widget_destroy(E);
  settle(&b);
  CHECK("the last one below quits: it closes", !more_drop(b.m, &x, &w, &h) && !gtk_widget_get_visible(dots(&b)));
  GtkWidget *F = app(&b, "F");
  CHECK("and doesn't open again by itself", IS(drop, "F") && !more_drop(b.m, &x, &w, &h));

  gtk_widget_hide(A);
  settle(&b);
  CHECK("an app that hides itself doesn't count", IS(b.tray, "CDF") && !gtk_widget_get_visible(dots(&b)));
  gtk_widget_show(A);
  settle(&b);
  CHECK("it counts again when it's back", strlen(names(b.tray)) == 3 && strlen(names(drop)) == 1);

  for (int i = 0; i < 12; i++) app(&b, "x");
  more_toggle(b.m);
  CHECK("many apps still fit", more_drop(b.m, &x, &w, &h) && h <= MORE_ROOM);

  /* Waybar cleans up as if every app were still on the bar */
  GList *below = gtk_container_get_children(GTK_CONTAINER(drop));
  GtkWidget *one = below->data;
  g_list_free(below);
  g_test_expect_message("Gtk", G_LOG_LEVEL_CRITICAL, "*old_link*"); /* only a line in the log */
  gtk_box_reorder_child(GTK_BOX(b.tray), one, 5);
  g_test_assert_expected_messages();
  gtk_container_remove(GTK_CONTAINER(b.tray), one);
  gtk_widget_destroy(one);
  settle(&b);
  CHECK("an app below quits: the rest stays", strlen(names(b.tray)) == 3 && strlen(names(drop)) == 12);

  more_free(b.m);
  settle(&b);
  CHECK("switched off: every app is back on the bar", strlen(names(b.tray)) == 3 + 12);
  gtk_widget_destroy(b.top);

  /* the bar's window goes first */
  b = bar_new();
  b.m = more_new(b.top, 36, changed, &b);
  for (int i = 0; i < 5; i++) app(&b, "x");
  more_toggle(b.m);
  gtk_widget_destroy(b.top);
  while (gtk_events_pending()) gtk_main_iteration();
  more_free(b.m);

  from_the_right = TRUE;
  b = bar_new();
  b.m = more_new(b.top, 36, changed, &b);
  for (int i = 0; i < 4; i++) app(&b, "x");
  GtkAllocation tray, mid, next;
  GList *group = gtk_container_get_children(GTK_CONTAINER(b.right));
  for (GList *i = group; i; i = i->next)
    if (GTK_IS_EVENT_BOX(i->data) && i->data != gtk_widget_get_parent(b.tray)) gtk_widget_get_allocation(i->data, &mid);
  g_list_free(group);
  gtk_widget_get_allocation(gtk_widget_get_parent(b.tray), &tray);
  gtk_widget_get_allocation(b.next, &next);
  CHECK("the dots are left of the icons", mid.width > 1 && mid.x < tray.x && tray.x < next.x);
  more_free(b.m);
  gtk_widget_destroy(b.top);
  from_the_right = FALSE;

  /* a bar without a tray */
  b = bar_new();
  gtk_widget_set_name(b.tray, "other");
  b.m = more_new(b.top, 36, changed, &b);
  more_toggle(b.m);
  CHECK("no tray: nothing happens", !more_drop(b.m, &x, &w, &h));
  more_free(b.m);
  gtk_widget_destroy(b.top);

  (void)C;
  (void)F;
  if (!bad) printf("more: all good\n");
  return bad != 0;
}
