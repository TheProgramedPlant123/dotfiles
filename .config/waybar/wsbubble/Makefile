# Builds the sliding-bubble workspace plug-in for Waybar.
# Run: make -C ~/.config/waybar/wsbubble   (then reload Waybar)
CFLAGS += -O3 -Wall -fPIC $(shell pkg-config --cflags gtk+-3.0 gtk-layer-shell-0)
LDLIBS += $(shell pkg-config --libs gtk+-3.0 gtk-layer-shell-0) -lm

wsbubble.so: wsbubble.c shape.c shape.h more.c more.h waybar_cffi_module.h ../../hypr/wallswipe/strip.h
	$(CC) $(CFLAGS) -shared -o $@ wsbubble.c shape.c more.c $(LDLIBS)

test: test_shape test_more
	./test_shape
	./test_more

test_shape: test_shape.c shape.c shape.h
	$(CC) -O2 -Wall -o $@ test_shape.c shape.c -lm

test_more: test_more.c more.c more.h
	$(CC) $(CFLAGS) -o $@ test_more.c more.c $(LDLIBS)

.PHONY: test clean
clean:
	rm -f wsbubble.so test_shape test_more
