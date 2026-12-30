/* Plays the live wallpaper that belongs to a still made by library.py. Starting
 * one takes a second or more, so the neighbours of the current one are kept
 * loaded: frozen, and out of sight thanks to slide.c. */
#pragma once
#include <glib.h>

/* tmp: a folder for the players only; a short path, or web wallpapers crash
 * (their socket goes there). slide: slide.so. height: of the screen.
 * cover(TRUE): it still has to load, keep its still on top; cover(FALSE): it is
 * on screen now, or it failed or was stopped */
void player_init(const char *live, const char *tmp, const char *slide, int height, void (*cover)(gboolean));
void player_show(const char *still);                   /* NULL or a normal picture: hide it */
void player_near(const char *next, const char *prev);  /* keep these loaded, and drop the rest */
gboolean player_visible(void);                         /* the one to show is on screen */
void player_hold(gboolean on);                         /* freeze it while a swipe covers it */
/* Call this every ten minutes or so. The desktop keeps telling the players about
 * windows and their titles; it drops one that has left 1 MB of that unread, and
 * a frozen one reads nothing. This wakes them for a moment to catch up. */
gboolean player_breathe(gpointer unused);
void player_battery(gboolean on); /* on battery videos and web pages freeze, or don't start; scenes go on */
