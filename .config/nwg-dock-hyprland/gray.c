/* Turns the dock's app icons gray. Loaded into nwg-dock-hyprland by dock.sh;
   it does nothing in any other program. Build: see Makefile. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <gtk/gtk.h>

/* Don't hand this library on to the apps you open from the dock. */
__attribute__((constructor)) static void stay_in_the_dock(void) {
    unsetenv("LD_PRELOAD");
}

GtkWidget *gtk_image_new_from_pixbuf(GdkPixbuf *pixbuf) {
    static GtkWidget *(*real)(GdkPixbuf *);
    if (!real)
        real = dlsym(RTLD_NEXT, "gtk_image_new_from_pixbuf");
    if (!pixbuf || strncmp(program_invocation_short_name, "nwg-dock", 8) != 0)
        return real(pixbuf);
    GdkPixbuf *gray = gdk_pixbuf_copy(pixbuf);
    if (!gray)
        return real(pixbuf);
    gdk_pixbuf_saturate_and_pixelate(pixbuf, gray, 0.0f, FALSE);
    GtkWidget *image = real(gray);
    g_object_unref(gray);
    return image;
}
