/* The three dots: with more than MORE_KEEP apps on the bar, the rest move into
 * a part of the glass that hangs down when you click the dots. This file looks
 * after the icons and the window; wsbubble.c draws the glass. */
#pragma once
#include <gtk/gtk.h>

#define MORE_KEEP 3  /* apps that stay on the bar */
#define MORE_END  18 /* the pill's round end, where nothing can hang from the middle of */
#define MORE_ROOM 96 /* see-through pixels below the bar for the glass to hang in */

typedef struct More More;

/* icons per row: five wide at first, and never more than two rows */
int more_cols(int n);

/* top: the bar's window, bar_h: the bar's height in it. changed is called when
 * more_drop's answer may be different. */
More *more_new(GtkWidget *top, int bar_h, void (*changed)(void *), void *data);

/* where the glass should hang down now, in the bar; FALSE = nowhere. It's either
 * the pill's left end or at least MORE_END away from it. */
gboolean more_drop(More *m, double *x, double *w, double *h);

/* how far it hangs down at this moment (0 = it's gone) */
void more_progress(More *m, double h);

void more_toggle(More *m);
void more_close(More *m);
void more_free(More *m);
