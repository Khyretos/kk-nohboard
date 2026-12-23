#include "hyprland.h"

#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace kk::hyprland {
namespace {

std::thread listener;
int listening = -1;

int open(const char* socketName) {
    const char *run = std::getenv("XDG_RUNTIME_DIR"), *id = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    if (!id || !*id) return -1;
    std::string path = (run && *run ? std::string(run) : "/run/user/" + std::to_string(getuid())) + "/hypr/" + id + "/" + socketName;
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    if (path.size() >= sizeof a.sun_path) return -1;
    std::memcpy(a.sun_path, path.c_str(), path.size() + 1);
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    timeval limit{1, 0}; // a desktop that hangs must not hang this program
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    if (connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0) return fd;
    close(fd);
    return -1;
}

std::string ask(const std::string& code) {
    int fd = open(".socket.sock");
    if (fd < 0) return "";
    std::string request = "/eval " + code, answer;
    if (send(fd, request.data(), request.size(), MSG_NOSIGNAL) == ssize_t(request.size())) {
        char buf[512];
        for (ssize_t n; (n = recv(fd, buf, sizeof buf, 0)) > 0;) answer.append(buf, size_t(n));
    }
    close(fd);
    return answer;
}

std::string rule(const std::string& name, const char* windowClass, bool enabled, const std::string& effects) {
    return "hl.window_rule({ name = \"" + name + "\", enabled = " + (enabled ? "true" : "false") + ", match = { class = \"^" + windowClass +
           "$\" }, " + effects + " })\n";
}

} // namespace

bool running() {
    const char* id = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    return id && *id;
}

std::string lua(const Rules& r) {
    const std::string bare = "no_blur = true, no_shadow = true, decorate = false, no_dim = true, no_anim = true, border_size = 0, rounding = 0";
    return rule("kk-nohboard-keys", kKeys, true, "float = true") +                          //
           rule("kk-nohboard-keys-top", kKeys, r.onTop, "pin = true") +                     //
           rule("kk-nohboard-keys-through", kKeys, r.clickThrough, "no_focus = true") +     //
           rule("kk-nohboard-keys-bare", kKeys, r.bare, bare) +                             //
           // The menu opens behind a pinned keyboard unless it is pinned too, and a pinned menu
           // gets no clicks unless it asks for them: they would go to the keyboard below it.
           rule("kk-nohboard-menu", kMenu, true, "float = true, allows_input = true, " + bare) +
           rule("kk-nohboard-menu-top", kMenu, r.onTop, "pin = true") +
           // Hyprland draws every floating window above the tiled ones, so a tiled panel is behind the keyboard.
           rule("kk-nohboard-panel", kPanel, true, "float = true") +
           rule("kk-nohboard-panel-top", kPanel, r.onTop, "pin = true") +
           // The window to choose a file belongs to another program. Tiled, it would open behind the panel.
           rule("kk-nohboard-files", "(.*portal.*|[Zz]enity|org[.]gnome[.]Nautilus)", r.files, "float = true") +
           rule("kk-nohboard-prompts", kPrompts, true, "float = true, pin = true, no_initial_focus = true, " + bare) + //
           rule("kk-nohboard-prompts-through", kPrompts, !r.placing, "no_focus = true") +   //
           // Without this a window that nothing manages gets no clicks, and it can't be dragged.
           rule("kk-nohboard-prompts-placing", kPrompts, r.placing, "allows_input = true");
}

bool apply(const Rules& r) { return ask(lua(r)) == "ok"; }

void pin(const char* windowClass, bool on) {
    ask(std::string("hl.dispatch(hl.dsp.window.pin({ window = \"class:^") + windowClass + "$\", action = \"" + (on ? "on" : "off") + "\" }))");
}

void raise(const char* windowClass) {
    ask(std::string("hl.dispatch(hl.dsp.window.alter_zorder({ mode = \"top\", window = \"class:^") + windowClass + "$\" }))");
}

void onReload(void (*callback)(void*), void* data) {
    if (listener.joinable() || (listening = open(".socket2.sock")) < 0) return;
    listener = std::thread([callback, data] {
        std::string text;
        char buf[1024];
        pollfd p{listening, POLLIN, 0};
        while (poll(&p, 1, -1) >= 0 || errno == EINTR) {
            ssize_t n = recv(listening, buf, sizeof buf, 0);
            if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
            if (n <= 0) break;
            text.append(buf, size_t(n));
            for (size_t end; (end = text.find('\n')) != std::string::npos; text.erase(0, end + 1))
                if (text.compare(0, 14, "configreloaded") == 0) callback(data);
        }
    });
}

void stop() {
    if (!listener.joinable()) return;
    shutdown(listening, SHUT_RDWR);
    listener.join();
    close(listening);
    listening = -1;
}

} // namespace kk::hyprland
