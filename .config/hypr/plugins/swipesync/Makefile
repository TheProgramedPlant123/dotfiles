# Builds the swipe-position plug-in for Hyprland. It must match the installed
# Hyprland exactly, so it is built again whenever Hyprland is updated.
CXXFLAGS += -O2 -std=c++26 -fPIC -fno-gnu-unique $(shell pkg-config --cflags hyprland pixman-1 libdrm)

swipesync.so: swipesync.cpp /usr/include/hyprland/src/version.h
	$(CXX) $(CXXFLAGS) -shared -o $@.tmp swipesync.cpp
	mv $@.tmp $@

clean:
	rm -f swipesync.so
