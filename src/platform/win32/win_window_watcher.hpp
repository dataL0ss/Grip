#pragma once

#ifdef _WIN32

#include <functional>
#include <string>

namespace grip {

// Foreground exe basename (with extension) and window title, for profile auto-switch.
class WinWindowWatcher {
public:
    explicit WinWindowWatcher(std::function<void(std::string exe, std::string title)> on_foreground);
    ~WinWindowWatcher();

    WinWindowWatcher(const WinWindowWatcher&) = delete;
    WinWindowWatcher& operator=(const WinWindowWatcher&) = delete;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

}  // namespace grip

#endif
