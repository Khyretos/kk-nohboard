#include "door.h"

#include <cstdint>
#include <cstdlib>
#include <string>
#include <thread>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace kk {
namespace {
// Every folder with files has its own door. The number is the same for the same folder in every start.
std::string nameFor(const std::filesystem::path& data) {
    std::error_code ec;
    auto full = std::filesystem::weakly_canonical(data, ec);
    uint64_t h = 14695981039346656037u;
    for (auto c : (ec ? data : full).native()) h = (h ^ uint64_t(c)) * 1099511628211u;
    return "kk-nohboard-" + std::to_string(h);
}
} // namespace

#ifdef _WIN32

struct Door::Impl {
    std::function<void()> knocked;
    HANDLE event = nullptr, wait = nullptr;
};

Door::Door(const std::filesystem::path& data, std::function<void()> knocked) : impl_(new Impl{std::move(knocked)}) {
    impl_->event = CreateEventA(nullptr, FALSE, FALSE, ("Local\\" + nameFor(data)).c_str());
    if (impl_->event)
        RegisterWaitForSingleObject(&impl_->wait, impl_->event, [](void* i, BOOLEAN) { static_cast<Impl*>(i)->knocked(); }, impl_.get(), INFINITE, WT_EXECUTEDEFAULT);
}
Door::~Door() {
    if (impl_->wait) UnregisterWaitEx(impl_->wait, INVALID_HANDLE_VALUE); // waits for a knock that is being answered
    if (impl_->event) CloseHandle(impl_->event);
}
bool Door::knock(const std::filesystem::path& data) {
    HANDLE e = OpenEventA(EVENT_MODIFY_STATE, FALSE, ("Local\\" + nameFor(data)).c_str());
    if (!e) return false;
    bool ok = SetEvent(e);
    CloseHandle(e);
    return ok;
}

#else

namespace {
bool address(const std::filesystem::path& data, sockaddr_un& a) {
    const char* dir = std::getenv("XDG_RUNTIME_DIR");
    std::string p = (dir && *dir ? std::string(dir) + "/" : "/tmp/" + std::to_string(getuid()) + "-") + nameFor(data);
    a = {};
    a.sun_family = AF_UNIX;
    if (p.size() >= sizeof a.sun_path) return false;
    std::memcpy(a.sun_path, p.c_str(), p.size() + 1);
    return true;
}
int openSocket() {
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s >= 0) fcntl(s, F_SETFD, FD_CLOEXEC);
    return s;
}
bool readable(int fd, int ms) {
    pollfd p{fd, POLLIN, 0};
    return poll(&p, 1, ms) > 0;
}
} // namespace

struct Door::Impl {
    sockaddr_un at{};
    int socket = -1, stop[2] = {-1, -1};
    std::thread thread;
};

Door::Door(const std::filesystem::path& data, std::function<void()> knocked) : impl_(new Impl) {
    Impl& i = *impl_;
    if (!address(data, i.at) || (i.socket = openSocket()) < 0) return;
    auto* a = reinterpret_cast<sockaddr*>(&i.at);
    unlink(i.at.sun_path); // left behind by a program that was stopped
    if (bind(i.socket, a, sizeof i.at) || chmod(i.at.sun_path, 0600) || listen(i.socket, 4) || pipe(i.stop)) return;
    i.thread = std::thread([&i, knocked = std::move(knocked)] {
        for (;;) {
            pollfd p[] = {{i.socket, POLLIN, 0}, {i.stop[0], POLLIN, 0}};
            if (poll(p, 2, -1) < 0) continue;
            if (p[1].revents) return;
            int c = accept(i.socket, nullptr, nullptr);
            if (c < 0) continue;
            bool told = write(c, "1", 1) == 1;
            close(c);
            if (told) knocked();
        }
    });
}
Door::~Door() {
    Impl& i = *impl_;
    if (i.thread.joinable()) {
        while (write(i.stop[1], "1", 1) < 0 && errno == EINTR) {}
        i.thread.join();
        unlink(i.at.sun_path);
    }
    for (int fd : {i.socket, i.stop[0], i.stop[1]})
        if (fd >= 0) close(fd);
}
bool Door::knock(const std::filesystem::path& data) {
    sockaddr_un a;
    struct stat st;
    // Only a door of this user: /tmp is for everybody.
    if (!address(data, a) || lstat(a.sun_path, &st) || !S_ISSOCK(st.st_mode) || st.st_uid != getuid()) return false;
    int s = openSocket();
    if (s < 0) return false;
    char answer = 0;
    bool ok = !connect(s, reinterpret_cast<sockaddr*>(&a), sizeof a) && readable(s, 2000) && read(s, &answer, 1) == 1;
    close(s);
    return ok;
}

#endif

} // namespace kk
