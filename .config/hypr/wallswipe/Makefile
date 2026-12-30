# Builds the ASCII wallpaper swipe. start.sh runs this; `make -j8 test` checks the logic.
PKGS = gtk+-3.0 gtk-layer-shell-0 epoxy gio-unix-2.0
CFLAGS += -O2 -Wall $(shell pkg-config --cflags $(PKGS))
LDLIBS += $(shell pkg-config --libs $(PKGS)) -lm
SRC = wallswipe.c order.c motion.c player.c

wallswipe: $(SRC) order.h motion.h player.h strip.h slide.so
	$(CC) $(CFLAGS) -o $@.tmp $(SRC) $(LDLIBS)
	mv $@.tmp $@

# goes into the wallpaper player, to keep loaded ones out of sight and show the bar what is on
slide.so: slide.c strip.h
	$(CC) -O2 -Wall -shared -fPIC $(shell pkg-config --cflags glib-2.0) -o $@.tmp $< -lwayland-client -lEGL -lpthread
	mv $@.tmp $@

PLAY = $(addprefix play-,play quick fail battery scene near odd breathe deaf slow web)
test: test-bin $(PLAY) test-library
	./test-bin
	rm -f test-bin test-player
$(PLAY): play-%: test-player
	./test-player -p /$*
test-library:
	grep -oP 'def \Ktest_\w+' test_library.py | xargs -P6 -I{} python3 test_library.py Library.{}
test-bin: test.c order.c motion.c order.h motion.h
	$(CC) $(CFLAGS) -o $@ test.c order.c motion.c $(LDLIBS)
test-player: test_player.c player.c player.h
	$(CC) $(CFLAGS) -DDEAF=2 -o $@ test_player.c player.c $(LDLIBS)

clean:
	rm -f wallswipe slide.so test-bin test-player
.PHONY: test test-library clean $(PLAY)
