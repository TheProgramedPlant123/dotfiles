#include "order.h"
#include <glib/gstdio.h>
#include <string.h>

static gboolean is_image(const char *name) {
  static const char *ends[] = {".jpg", ".jpeg", ".png", ".webp", ".bmp", ".gif", ".tif", ".tiff", NULL};
  if (name[0] == '.') return FALSE;
  char *low = g_ascii_strdown(name, -1);
  gboolean yes = FALSE;
  for (int i = 0; ends[i] && !yes; i++) yes = g_str_has_suffix(low, ends[i]);
  g_free(low);
  return yes;
}

static int by_name(gconstpointer a, gconstpointer b) {
  char *x = g_utf8_casefold(*(char **)a, -1), *y = g_utf8_casefold(*(char **)b, -1);
  int r = strcmp(x, y);
  g_free(x);
  g_free(y);
  return r ? r : strcmp(*(char **)a, *(char **)b);
}

GPtrArray *order_list(const char *dir) {
  GPtrArray *list = g_ptr_array_new_with_free_func(g_free);
  GDir *d = g_dir_open(dir, 0, NULL);
  const char *name;
  while (d && (name = g_dir_read_name(d)))
    if (is_image(name)) g_ptr_array_add(list, g_build_filename(dir, name, NULL));
  if (d) g_dir_close(d);
  g_ptr_array_sort(list, by_name);
  return list;
}

static gboolean same_file(const char *a, const char *b) {
  GStatBuf x, y;
  if (g_stat(a, &x) || g_stat(b, &y) || x.st_size != y.st_size || !x.st_size) return FALSE;
  GMappedFile *m = g_mapped_file_new(a, FALSE, NULL), *n = g_mapped_file_new(b, FALSE, NULL);
  gboolean same = m && n && g_mapped_file_get_length(m) == g_mapped_file_get_length(n) &&
                  !memcmp(g_mapped_file_get_contents(m), g_mapped_file_get_contents(n),
                          g_mapped_file_get_length(m));
  if (m) g_mapped_file_unref(m);
  if (n) g_mapped_file_unref(n);
  return same;
}

int order_find(GPtrArray *list, const char *wall, const char *hint) {
  int found = -1;
  for (guint i = 0; i < list->len; i++) {
    gboolean hinted = hint && !strcmp(list->pdata[i], hint);
    if ((found < 0 || hinted) && same_file(list->pdata[i], wall)) {
      if (hinted || !hint) return i;
      found = i;
    }
  }
  return found;
}

int order_step(int n, int at, int dir) {
  if (n < 1) return -1;
  if (at < 0) return dir > 0 ? 0 : n - 1;
  return (at + dir + n) % n;
}

GPtrArray *order_all(const char *live, const char *dir) {
  GPtrArray *list = g_ptr_array_new_with_free_func(g_free);
  char *path = g_build_filename(live, "list", NULL), *text = NULL;
  g_file_get_contents(path, &text, NULL, NULL);
  char **lines = g_strsplit(text ? text : "", "\n", -1);
  for (int i = 0; lines[i]; i++) {
    gsize n = strspn(lines[i], "0123456789");
    if (!n || lines[i][n] != '\t') continue;
    char *name = g_strdup_printf("%.*s.png", (int)n, lines[i]), *still = g_build_filename(live, name, NULL);
    if (g_file_test(still, G_FILE_TEST_EXISTS)) g_ptr_array_add(list, still);
    else g_free(still);
    g_free(name);
  }
  GPtrArray *normal = order_list(dir);
  g_ptr_array_extend(list, normal, (GCopyFunc)g_strdup, NULL);
  g_ptr_array_unref(normal);
  g_strfreev(lines);
  g_free(text);
  g_free(path);
  return list;
}
