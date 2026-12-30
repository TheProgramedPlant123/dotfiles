/* Which wallpaper comes next: alphabetical, capitals ignored, looping. */
#pragma once
#include <glib.h>

GPtrArray *order_list(const char *dir);                                    /* full paths, sorted */
int order_find(GPtrArray *list, const char *wall, const char *hint);       /* -1 = not in the list */
int order_step(int n, int at, int dir);                                    /* dir +1 next, -1 previous */
GPtrArray *order_all(const char *live, const char *dir);                   /* library.py's stills, then order_list(dir) */
