/* The outline of one pill of the bar's glass, with or without a part that
 * hangs down from it (the dropdown behind the three dots). */
#pragma once

typedef struct {
  double x0, width, h;           /* the pill */
  double drop_x, drop_w, drop_h; /* the part that hangs down; drop_h 0 = none.
                                  * drop_x = x0: straight down from the left end */
} Shape;

/* pixels inside the edge (negative = outside); nx, ny = the way the edge faces
 * (both NULL: not needed) */
double shape_in(const Shape *s, double x, double y, double *nx, double *ny);
