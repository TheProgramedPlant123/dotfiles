#include "motion.h"
#include <math.h>

/* signed position: + up, - down */
static double pos(const Motion *m) { return m->p * m->dir; }

void motion_begin(Motion *m) {
  *m = (Motion){.dir = 1, .held = TRUE, .last_ms = -1};
}

void motion_drag(Motion *m, double dy, double ms) {
  double from = pos(m), to = CLAMP(from - dy / TRAVEL, -1, 1);
  if (to != 0) m->dir = to < 0 ? -1 : 1;
  m->p = fabs(to);
  if (m->last_ms >= 0 && ms > m->last_ms) {
    /* finger speed, smoothed over about 40 ms; + = away from the start */
    double dt = ms - m->last_ms, now = -dy / TRAVEL * m->dir / dt * 1000;
    m->v += (now - m->v) * (1 - exp(-dt / 40));
  }
  m->last_ms = ms;
}

void motion_release(Motion *m, double ms) {
  if (m->last_ms >= 0 && ms - m->last_ms > 80) m->v = 0; /* had stopped */
  m->target = m->v > FLICK ? 1 : m->v < -FLICK ? 0 : m->p > COMMIT;
  m->held = FALSE;
  m->moving = TRUE;
}

gboolean motion_step(Motion *m, double dt) {
  if (!m->moving) return FALSE;
  double damping = 2 * sqrt(STIFFNESS);
  for (double t = 0; t < dt; t += 1.0 / 480) {
    double h = MIN(1.0 / 480, dt - t);
    m->v += (STIFFNESS * (m->target - m->p) - damping * m->v) * h;
    m->p += m->v * h;
  }
  if (m->p < 0 || m->p > 1) m->p = CLAMP(m->p, 0, 1), m->v = 0;
  if (fabs(m->p - m->target) < 0.003 && fabs(m->v) < 0.05) {
    m->p = m->target;
    m->v = 0;
    m->moving = FALSE;
  }
  return m->moving;
}
