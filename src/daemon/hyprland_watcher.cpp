#include "daemon/hyprland_watcher.hpp"

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace grip {

HyprlandWatcher::~HyprlandWatcher() {
    close();
}

bool HyprlandWatcher::connect() {
    close();
    const char* sig = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
    const char* xdg = std::getenv("XDG_RUNTIME_DIR");
    if (!sig || !*sig || !xdg || !*xdg) return false;

    std::string sock_path = std::string(xdg) + "/hypr/" + sig + "/.socket2.sock";
    if (sock_path.size() >= sizeof(sockaddr_un::sun_path)) return false;

    int s = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (s < 0) return false;

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
    if (::connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0 && errno != EINPROGRESS) {
        ::close(s);
        return false;
    }
    fd_ = s;
    buf_.clear();
    return true;
}

void HyprlandWatcher::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    buf_.clear();
}

void HyprlandWatcher::handle_readable(const WindowCallback& cb) {
    if (fd_ < 0) return;
    char tmp[1024];
    while (true) {
        ssize_t n = ::read(fd_, tmp, sizeof(tmp));
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            close();
            return;
        }
        if (n == 0) {
            close();
            return;
        }
        buf_.append(tmp, static_cast<size_t>(n));
    }

    size_t pos = 0;
    while ((pos = buf_.find('\n')) != std::string::npos) {
        std::string line = buf_.substr(0, pos);
        buf_.erase(0, pos + 1);
        constexpr std::string_view kPrefix = "activewindow>>";
        if (line.rfind(kPrefix, 0) == 0) {
            auto payload = line.substr(kPrefix.size());
            auto comma = payload.find(',');
            if (comma != std::string::npos && cb) {
                cb(payload.substr(0, comma), payload.substr(comma + 1));
            }
        }
    }
}

}  // namespace grip
