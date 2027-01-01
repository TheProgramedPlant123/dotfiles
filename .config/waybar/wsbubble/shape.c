#include "shape.h"

#include <math.h>

#define DROP_R 16.0 /* how round the lower corners of the hanging part are */
#define NECK_R 12.0 /* how round the inner corners are, where it leaves the pill */

#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define CLAMP(v, lo, hi) MAX(lo, MIN(v, hi))

/* a rounded box from x, y: pixels inside its edge */
static double box_in(double x, double y, double w, double h, double r) {
  double qx = fabs(x - w / 2) - (w / 2 - r), qy = fabs(y - h / 2) - (h / 2 - r);
  return r - hypot(MAX(qx, 0), MAX(qy, 0)) - MIN(MAX(qx, qy), 0);
}

/* the part that hangs down: only its lower corners are round */
static double drop_in(const Shape *s, double x, double y) {
  double w = s->drop_w, h = s->h / 2 + s->drop_h, r = MIN(DROP_R, MIN(w, h) / 2);
  x -= s->drop_x, y -= s->h / 2;
  return box_in(x, y, w, h, y < h / 2 ? 0 : r);
}

static double pill_in(const Shape *s, double x, double y) {
  return box_in(x - s->x0, y, s->width, s->h, MIN(s->h, s->width) / 2);
}

/* both parts as one piece of glass, with round inner corners between them */
static double joined_in(const Shape *s, double x, double y) {
  double a = -pill_in(s, x, y), b = -drop_in(s, x, y);
  double r = MIN(NECK_R, s->drop_h), near = MIN(a, b);
  if (near >= r) return -near;
  /* from the pill's end there is no inner corner on that side */
  if (s->drop_x <= s->x0 && x < s->drop_x + s->drop_w / 2) return -near;
  double round = r - hypot(CLAMP(r - a, 0, r), CLAMP(r - b, 0, r));
  return -MIN(near, round);
}

double shape_in(const Shape *s, double x, double y, double *nx, double *ny) {
  if (s->drop_h > 0 && s->drop_w > 0) {
    if (!nx) return joined_in(s, x, y);
    const double e = 0.05;
    double dx = joined_in(s, x - e, y) - joined_in(s, x + e, y);
    double dy = joined_in(s, x, y - e) - joined_in(s, x, y + e), len = hypot(dx, dy);
    *nx = len > 1e-9 ? dx / len : 0;
    *ny = len > 1e-9 ? dy / len : 1;
    return joined_in(s, x, y);
  }
  if (!nx) return pill_in(s, x, y);
  double r = MIN(s->h, s->width) / 2, px = x - s->x0;
  double qx = fabs(px - s->width / 2) - (s->width / 2 - r), qy = fabs(y - s->h / 2) - (s->h / 2 - r);
  double ox = MAX(qx, 0), oy = MAX(qy, 0), far = hypot(ox, oy);
  *nx = (far > 1e-4 ? ox / far : (qx > qy)) * (px < s->width / 2 ? -1 : 1);
  *ny = (far > 1e-4 ? oy / far : (qx <= qy)) * (y < s->h / 2 ? -1 : 1);
  return pill_in(s, x, y);
}
