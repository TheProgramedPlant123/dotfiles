# Builds lock-activity (tells the lock screen when the mouse and keys are quiet)
XML = /usr/share/wayland-protocols/staging/ext-idle-notify/ext-idle-notify-v1.xml

lock-activity: activity.c ext-idle-notify-v1.h ext-idle-notify-v1.c
	$(CC) -O2 -Wall $(CPPFLAGS) -o $@ activity.c ext-idle-notify-v1.c -lwayland-client

ext-idle-notify-v1.h:
	wayland-scanner client-header $(XML) $@

ext-idle-notify-v1.c:
	wayland-scanner private-code $(XML) $@

clean:
	rm -f lock-activity ext-idle-notify-v1.h ext-idle-notify-v1.c
