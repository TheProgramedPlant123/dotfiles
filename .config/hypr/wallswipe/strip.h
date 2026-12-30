/* The top of the screen while the band moves, shared with the bar's glass
 * (~/.config/waybar/wsbubble). File: $XDG_RUNTIME_DIR/wallswipe-strip */
#pragma once
#include <glib.h>

#define STRIP_MAGIC 0x57535031u /* "WSP1" */
#define STRIP_ROWS  140

typedef struct {
  guint32 magic, w, h;
  gint seq;    /* goes up with every new picture; 0 = wallswipe just started */
  gint active; /* 1 while a swipe is on screen */
  guint32 pad[11];
  /* w * h RGBA pixels follow, top row first */
} Strip;

#define STRIP_BYTES(w, h) (sizeof(Strip) + (gsize)(w) * (h) * 4)

/* The same rows of a live wallpaper, for as long as it moves. slide.c writes
 * them, picture number seq into half seq & 1, and then pokes the bar.
 * File: $XDG_RUNTIME_DIR/wallswipe-live; the bar listens on .../wallswipe-bar */
#define LIVE_BYTES(w, h) (sizeof(Strip) + 2 * (gsize)(w) * (h) * 4)
