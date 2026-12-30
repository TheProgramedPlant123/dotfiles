/* livelock: lets a moving wallpaper go on behind the lock screen.
 *
 * While locked, Hyprland paints everything behind the lock screen black, so
 * nobody can see your windows. This draws the wallpaper player (and nothing
 * else) on top of that black. If anything goes wrong, it simply stays black.
 *
 * $XDG_RUNTIME_DIR/lock-live says whether there is one on screen; the lock
 * screen reads it (scripts/lockmedia/back.sh) and then leaves out its still
 * picture. Built and loaded by load.sh.
 */
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/state/MonitorState.hpp>

#include <cstdlib>
#include <fstream>
#include <stdexcept>

static CHyprSignalListener g_frame;
static CFunctionHook*      g_hook = nullptr;
static int                 g_told = -1;

typedef void (*primer_t)(Render::IHyprRenderer*, Render::CRenderContext&, PHLMONITOR);

/* (with a second screen it stays still: the wallpaper only moves on one)
 * the player whose picture is on this screen (the ones being loaded wait below it) */
static PHLLS wallpaper(PHLMONITOR m) {
    if (!m)
        return nullptr;
    for (const auto& ref : m->m_layerSurfaceLayers[1 /* bottom */]) {
        const auto LS = ref.lock();
        if (LS && LS->mapped() && LS->m_namespace == "linux-wallpaperengine" && std::abs(LS->m_geometry.y - m->m_position.y) < 1)
            return LS;
    }
    return nullptr;
}

static void tell(bool live) {
    if (g_told == (int)live)
        return;
    g_told = live;
    const char *DIR = getenv("XDG_RUNTIME_DIR"), *ME = getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (DIR)
        std::ofstream(std::string(DIR) + "/lock-live") << (live && ME ? ME : "") << "\n";
}

static void primer(Render::IHyprRenderer* self, Render::CRenderContext& ctx, PHLMONITOR m) {
    ((primer_t)g_hook->m_original)(self, ctx, m); /* the black */
    if (const auto LS = wallpaper(m))
        self->renderLayer(ctx, LS, m, Time::steadyNow(), false, false, true);
}

APICALL EXPORT std::string PLUGIN_API_VERSION() {
    return HYPRLAND_API_VERSION;
}

APICALL EXPORT PLUGIN_DESCRIPTION_INFO PLUGIN_INIT(HANDLE handle) {
    /* refuse to run on a different Hyprland than the one it was built for */
    const std::string RUNNING = __hyprland_api_get_hash();
    if (!RUNNING.starts_with(GIT_COMMIT_HASH) || RUNNING != __hyprland_api_get_client_hash())
        throw std::runtime_error("[livelock] built for another Hyprland version");

    for (const auto& f : HyprlandAPI::findFunctionsByName(handle, "renderSessionLockPrimer"))
        if (f.demangled.contains("IHyprRenderer::renderSessionLockPrimer("))
            g_hook = HyprlandAPI::createFunctionHook(handle, f.address, (void*)&primer);
    if (!g_hook || !g_hook->hook())
        throw std::runtime_error("[livelock] can't find the lock screen's background");

    g_frame = Event::bus()->m_events.render.pre.listen([](PHLMONITOR m) { tell(wallpaper(m) && State::monitorState()->monitors().size() == 1); });
    return {"livelock", "Lets the moving wallpaper go on behind the lock screen", "cristian", "1.0"};
}

APICALL EXPORT void PLUGIN_EXIT() {
    g_frame.reset();
    tell(false);
}
