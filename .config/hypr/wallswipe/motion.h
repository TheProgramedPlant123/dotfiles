/* Turns finger movement into how far the band has travelled (p, 0..1). */
#pragma once
#include <glib.h>

#define TRAVEL     200.0  /* finger distance for the whole screen; lower = more sensitive */
#define COMMIT     (1.0 / 3) /* let go past this and the wallpaper changes */
#define FLICK      1.2    /* or when moving faster than this (screens per second) */
#define STIFFNESS  170.0  /* the glide after letting go */

typedef struct {
  double p, v, target;
  int dir;               /* +1 fingers went up (next), -1 down (previous) */
  gboolean held, moving; /* fingers on the pad / gliding */
  double last_ms;
} Motion;

void motion_begin(Motion *m);
void motion_drag(Motion *m, double dy, double ms); /* dy < 0 = up */
void motion_release(Motion *m, double ms);
gboolean motion_step(Motion *m, double dt); /* TRUE while still gliding */
