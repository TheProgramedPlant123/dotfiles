# Builds the moving-lock-screen plug-in for Hyprland. It must match the installed
# Hyprland exactly, so it is built again whenever Hyprland is updated.
CXXFLAGS += -O2 -std=c++26 -fPIC -fno-gnu-unique -fno-access-control $(shell pkg-config --cflags hyprland pixman-1 libdrm)

livelock.so: livelock.cpp /usr/include/hyprland/src/version.h
	$(CXX) $(CXXFLAGS) -shared -o $@.tmp livelock.cpp
	mv $@.tmp $@

clean:
	rm -f livelock.so
