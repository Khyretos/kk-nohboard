#include "platform.h"

#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#include <dlfcn.h>
#include <unistd.h>
#include <wayland-client-core.h>

#include <cstdlib>
#include <cstring>

namespace kk {
namespace {

std::filesystem::path home() {
    const char* h = std::getenv("HOME");
    return h && *h ? h : ".";
}
std::filesystem::path xdgData() {
    const char* d = std::getenv("XDG_DATA_HOME");
    return d && *d ? std::filesystem::path(d) : home() / ".local/share";
}

bool throughX11(Display* dpy, Window w, bool on) {
    static void* ext = dlopen("libXext.so.6", RTLD_LAZY);
    static void* x11 = dlopen("libX11.so.6", RTLD_LAZY);
    if (!ext || !x11) return false;
    static auto rects = reinterpret_cast<decltype(&XShapeCombineRectangles)>(dlsym(ext, "XShapeCombineRectangles"));
    static auto mask = reinterpret_cast<decltype(&XShapeCombineMask)>(dlsym(ext, "XShapeCombineMask"));
    static auto flush = reinterpret_cast<decltype(&XFlush)>(dlsym(x11, "XFlush"));
    if (!rects || !mask || !flush) return false;
    if (on) rects(dpy, w, ShapeInput, 0, 0, nullptr, 0, ShapeSet, Unsorted);
    else mask(dpy, w, ShapeInput, 0, 0, None, ShapeSet);
    flush(dpy);
    return true;
}

// Wayland: an empty input region. The interfaces come from the library, so there is nothing to link.
struct Wayland {
    void* lib = dlopen("libwayland-client.so.0", RTLD_LAZY);
    template <class F> F* fn(const char* n) { return reinterpret_cast<F*>(lib ? dlsym(lib, n) : nullptr); }
    decltype(&wl_proxy_marshal_flags) marshal = fn<decltype(wl_proxy_marshal_flags)>("wl_proxy_marshal_flags");
    decltype(&wl_proxy_add_listener) listen = fn<decltype(wl_proxy_add_listener)>("wl_proxy_add_listener");
    decltype(&wl_proxy_destroy) destroy = fn<decltype(wl_proxy_destroy)>("wl_proxy_destroy");
    decltype(&wl_proxy_create_wrapper) wrap = fn<decltype(wl_proxy_create_wrapper)>("wl_proxy_create_wrapper");
    decltype(&wl_proxy_wrapper_destroy) unwrap = fn<decltype(wl_proxy_wrapper_destroy)>("wl_proxy_wrapper_destroy");
    decltype(&wl_proxy_set_queue) setQueue = fn<decltype(wl_proxy_set_queue)>("wl_proxy_set_queue");
    decltype(&wl_display_create_queue) queue = fn<decltype(wl_display_create_queue)>("wl_display_create_queue");
    decltype(&wl_event_queue_destroy) endQueue = fn<decltype(wl_event_queue_destroy)>("wl_event_queue_destroy");
    decltype(&wl_display_roundtrip_queue) roundtrip = fn<decltype(wl_display_roundtrip_queue)>("wl_display_roundtrip_queue");
    decltype(&wl_display_flush) flush = fn<decltype(wl_display_flush)>("wl_display_flush");
    const wl_interface* registry = fn<const wl_interface>("wl_registry_interface");
    const wl_interface* compositor = fn<const wl_interface>("wl_compositor_interface");
    const wl_interface* region = fn<const wl_interface>("wl_region_interface");
    bool ok() const {
        return marshal && listen && destroy && wrap && unwrap && setQueue && queue && endQueue && roundtrip && flush && registry &&
               compositor && region;
    }
};

bool throughWayland(wl_display* dpy, wl_proxy* surface, bool on) {
    static Wayland wl;
    if (!wl.ok()) return false;
    // Numbers of the requests, from wayland.xml.
    enum { DisplayGetRegistry = 1, RegistryBind = 0, CompositorCreateRegion = 1, RegionDestroy = 0, SurfaceCommit = 6, SurfaceSetInputRegion = 5 };
    static wl_proxy* compositor = nullptr;
    static wl_display* of = nullptr;
    if (on && (!compositor || of != dpy)) {
        of = dpy;
        wl_event_queue* q = wl.queue(dpy); // apart from the events of SDL
        auto* wrapped = static_cast<wl_proxy*>(wl.wrap(dpy));
        wl.setQueue(wrapped, q);
        wl_proxy* reg = wl.marshal(wrapped, DisplayGetRegistry, wl.registry, 1, 0, nullptr);
        static const struct {
            void (*global)(void*, wl_proxy*, uint32_t, const char*, uint32_t);
            void (*remove)(void*, wl_proxy*, uint32_t);
        } listener{[](void*, wl_proxy* r, uint32_t name, const char* interface, uint32_t) {
                       if (!std::strcmp(interface, "wl_compositor"))
                           compositor = wl.marshal(r, RegistryBind, wl.compositor, 1, 0, name, wl.compositor->name, 1, nullptr);
                   },
                   [](void*, wl_proxy*, uint32_t) {}};
        wl.listen(reg, reinterpret_cast<void (**)(void)>(const_cast<void*>(static_cast<const void*>(&listener))), nullptr);
        wl.roundtrip(dpy, q);
        if (compositor) wl.setQueue(compositor, nullptr);
        wl.destroy(reg);
        wl.unwrap(wrapped);
        wl.endQueue(q);
        if (!compositor) return false;
    }
    if (on) {
        wl_proxy* region = wl.marshal(compositor, CompositorCreateRegion, wl.region, 1, 0, nullptr);
        wl.marshal(surface, SurfaceSetInputRegion, nullptr, 1, 0, region);
        wl.marshal(region, RegionDestroy, nullptr, 1, WL_MARSHAL_FLAG_DESTROY);
    } else {
        wl.marshal(surface, SurfaceSetInputRegion, nullptr, 1, 0, nullptr);
    }
    wl.marshal(surface, SurfaceCommit, nullptr, 1, 0);
    wl.flush(dpy);
    return true;
}

} // namespace

bool setClickThrough(SDL_Window* w, bool on) {
    SDL_PropertiesID p = SDL_GetWindowProperties(w);
    if (auto* dpy = static_cast<Display*>(SDL_GetPointerProperty(p, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr)))
        return throughX11(dpy, Window(SDL_GetNumberProperty(p, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)), on);
    auto* dpy = static_cast<wl_display*>(SDL_GetPointerProperty(p, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr));
    auto* surface = static_cast<wl_proxy*>(SDL_GetPointerProperty(p, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr));
    return dpy && surface && throughWayland(dpy, surface, on);
}

void endWithDesktop() {
    void* x11 = dlopen("libX11.so.6", RTLD_LAZY);
    auto set = reinterpret_cast<decltype(&XSetIOErrorHandler)>(x11 ? dlsym(x11, "XSetIOErrorHandler") : nullptr);
    // Not exit(): that cleans up under threads that are still running.
    if (set) set([](Display*) -> int { _exit(1); });
}

std::filesystem::path dataDir() { return xdgData() / "kk-nohboard"; }
std::vector<std::filesystem::path> oldDataDirs() { return {xdgData() / "NohBoard/NohBoard Qt", xdgData() / "NohBoard"}; }

std::vector<std::filesystem::path> fontDirs() {
    std::vector<std::filesystem::path> v{xdgData() / "fonts", home() / ".fonts"};
    const char* dirs = std::getenv("XDG_DATA_DIRS");
    std::string all = dirs && *dirs ? dirs : "/usr/local/share:/usr/share";
    if ((":" + all + ":").find(":/usr/share") == std::string::npos) all += ":/usr/share"; // AppImage and Flatpak change it
    for (size_t at = 0; at <= all.size();) {
        size_t end = std::min(all.find(':', at), all.size());
        if (end > at) v.push_back(std::filesystem::path(all.substr(at, end - at)) / "fonts");
        at = end + 1;
    }
    v.push_back("/run/host/fonts");
    v.push_back("/run/current-system/sw/share/X11/fonts"); // NixOS
    return v;
}

void belongsTo(SDL_Window*, SDL_Window*) {}
void catchRightClicks(SDL_Window*) {}

bool onTopNeedsHelp() { return SDL_GetCurrentVideoDriver() && !std::strcmp(SDL_GetCurrentVideoDriver(), "wayland"); }

} // namespace kk
