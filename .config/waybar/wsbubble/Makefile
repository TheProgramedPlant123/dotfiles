# Builds the sliding-bubble workspace plug-in for Waybar.
# Run: make -C ~/.config/waybar/wsbubble   (then reload Waybar)
CFLAGS += -O2 -Wall -fPIC $(shell pkg-config --cflags gtk+-3.0)
LDLIBS += $(shell pkg-config --libs gtk+-3.0) -lm

wsbubble.so: wsbubble.c waybar_cffi_module.h
	$(CC) $(CFLAGS) -shared -o $@ wsbubble.c $(LDLIBS)

clean:
	rm -f wsbubble.so
