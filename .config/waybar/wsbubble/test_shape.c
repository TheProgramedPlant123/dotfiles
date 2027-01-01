/* Run: make test */
#include "shape.h"
#include <math.h>
#include <stdio.h>

static int bad;
#define CHECK(what, ok) do { if (!(ok)) { bad++; printf("FAIL %s (line %d)\n", what, __LINE__); } } while (0)
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))

/* what the glass used before it could hang down */
static double old_in(double x0, double width, double H, double x, double y, double *nx, double *ny) {
  double r = MIN(H, width) / 2, px = x - x0;
  double qx = fabs(px - width / 2) - (width / 2 - r), qy = fabs(y - H / 2) - (H / 2 - r);
  double ox = MAX(qx, 0), oy = MAX(qy, 0), far = hypot(ox, oy);
  *nx = far > 1e-4 ? ox / far : (qx > qy);
  *ny = far > 1e-4 ? oy / far : (qx <= qy);
  *nx *= px < width / 2 ? -1 : 1;
  *ny *= y < H / 2 ? -1 : 1;
  return r - far - MIN(MAX(qx, qy), 0);
}

int main(void) {
  double nx, ny, ox, oy;

  Shape plain = {100, 400, 36, 0, 0, 0};
  int same = 1;
  for (double y = -3; y < 40; y += .5)
    for (double x = 90; x < 510; x += .5) {
      double a = shape_in(&plain, x, y, &nx, &ny), b = old_in(100, 400, 36, x, y, &ox, &oy);
      if (fabs(a - b) > 1e-9 || fabs(nx - ox) > 1e-9 || fabs(ny - oy) > 1e-9) same = 0;
    }
  CHECK("without a drop nothing changes", same);

  Shape s = {100, 400, 36, 150, 120, 40};
  CHECK("no rim across the neck", shape_in(&s, 210, 36, &nx, &ny) > 10);
  CHECK("bottom edge is where it should be", fabs(shape_in(&s, 210, 76, &nx, &ny)) < .01);
  shape_in(&s, 210, 75, &nx, &ny);
  CHECK("bottom edge faces down", ny > .99 && fabs(nx) < .01);
  CHECK("below the drop is outside", shape_in(&s, 210, 77, &nx, &ny) < 0);
  CHECK("beside the drop is outside", shape_in(&s, 400, 40, &nx, &ny) < 0);
  CHECK("the inner corner is filled round", shape_in(&s, 148, 38, &nx, &ny) > 0);
  CHECK("the drop's lower corner is round", shape_in(&s, 151, 75, &nx, &ny) < 0);
  shape_in(&s, 151, 56, &nx, &ny);
  CHECK("the drop's left side faces left", nx < -.99);
  CHECK("the far end of the pill is as before",
        fabs(shape_in(&s, 490, 10, &nx, &ny) - old_in(100, 400, 36, 490, 10, &ox, &oy)) < 1e-9);

  Shape end = {100, 400, 36, 100, 80, 40}; /* from the pill's left end */
  int straight = 1;
  for (double y = 18; y <= 58; y += 1)
    if (fabs(shape_in(&end, 100, y, &nx, &ny)) > .01) straight = 0;
  CHECK("at the pill's end its side is one straight line", straight);
  CHECK("the end above it stays round", shape_in(&end, 102, 3, &nx, &ny) < 0);
  CHECK("its inner corner on the other side is still round", shape_in(&end, 182, 38, &nx, &ny) > 0);

  /* seen from outside up to EDGE inside; deeper, the glass is flat anyway */
  Shape tiny = s;
  tiny.drop_h = .01;
  double jump = 0;
  for (double y = -3; y < 40; y += .5)
    for (double x = 90; x < 510; x += .5) {
      double a = shape_in(&tiny, x, y, &nx, &ny), b = old_in(100, 400, 36, x, y, &ox, &oy);
      if (MIN(a, b) < 13) jump = MAX(jump, fabs(a - b));
    }
  CHECK("it starts without a jump", jump < .1);

  if (!bad) printf("shape: all good\n");
  return bad != 0;
}
