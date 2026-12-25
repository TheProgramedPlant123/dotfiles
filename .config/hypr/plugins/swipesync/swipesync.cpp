/* swipesync: tells the Waybar bubble where your fingers are during a
 * workspace swipe. It only reads Hyprland's own swipe position; it never
 * changes how the swipe works.
 *
 * While you swipe, each new frame sends one line on Hyprland's event socket:
 *   wsswipe>>FROM,TO,PROGRESS     e.g. wsswipe>>2,3,0.412
 * and when the fingers lift:
 *   wsswipe>>end
 *
 * Built and loaded by load.sh.
 */
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/ipc/s2/S2.hpp>
#include <hyprland/src/managers/input/UnifiedWorkspaceSwipeGesture.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/state/WorkspaceState.hpp>
#include <hyprland/src/workspace/HLWorkspace.hpp>

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

static CHyprSignalListener g_frame;
static bool                g_swiping = false;
static std::string         g_last;

static void send(const std::string& data) {
    if (data == g_last)
        return;
    g_last = data;
    IPC::Socket2::sock()->postEvent({"wsswipe", data});
}

/* the nearest workspace on this monitor to the left (dir -1) or right (dir 1) */
static long neighbour(PHLMONITOR monitor, long from, int dir) {
    long best = 0;
    for (const auto& w : State::Workspace::state()->workspaces()) {
        if (!w || w->m_monitor != monitor || !w->numberedID())
            continue;
        const long id = *w->numberedID();
        if ((id - from) * dir > 0 && (!best || (best - id) * dir > 0))
            best = id;
    }
    return best ? best : from + dir; /* swiping past the last one makes a new one */
}

static void onFrame(PHLMONITOR monitor) {
    if (!g_pUnifiedWorkspaceSwipe || !g_pUnifiedWorkspaceSwipe->isGestureInProgress()) {
        if (g_swiping) {
            g_swiping = false;
            send("end");
        }
        return;
    }
    if (!monitor || monitor != Desktop::focusState()->monitor())
        return;
    const auto WS = monitor->m_activeWorkspace;
    if (!WS || !WS->numberedID())
        return;

    /* how far the current workspace has been dragged, as a part of the screen */
    const auto   OFFSET = WS->m_renderOffset->value();
    const double MOVED  = -(OFFSET.x / monitor->m_size.x + OFFSET.y / monitor->m_size.y);
    const long   FROM   = *WS->numberedID();
    const long   TO     = neighbour(monitor, FROM, MOVED < 0 ? -1 : 1);
    if (TO < 1)
        return;

    g_swiping = true;
    send(std::format("{},{},{:.4f}", FROM, TO, std::min(std::abs(MOVED), 1.0)));
}

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    /* refuse to run on a different Hyprland than the one it was built for */
    const std::string RUNNING = __hyprland_api_get_hash();
    if (!RUNNING.starts_with(GIT_COMMIT_HASH) || RUNNING != __hyprland_api_get_client_hash())
        throw std::runtime_error("[swipesync] built for another Hyprland version");

    g_frame = Event::bus()->m_events.render.pre.listen([](PHLMONITOR m) { onFrame(m); });
    return {"swipesync", "Sends the workspace swipe position to the Waybar bubble", "cristian", "1.0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    g_frame.reset();
}
