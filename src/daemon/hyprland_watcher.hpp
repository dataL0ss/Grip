#pragma once

#include <functional>
#include <string>

namespace grip {

// Listens to Hyprland's event socket2 for activewindow>>class,title events (zero polling).
class HyprlandWatcher {
public:
    using WindowCallback = std::function<void(const std::string& win_class, const std::string& title)>;

    HyprlandWatcher() = default;
    ~HyprlandWatcher();

    bool connect();
    void close();
    int fd() const { return fd_; }

    // Call when fd() is readable; invokes cb for each activewindow event.
    void handle_readable(const WindowCallback& cb);

private:
    int fd_ = -1;
    std::string buf_;
};

}  // namespace grip
