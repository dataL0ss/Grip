#pragma once

#ifdef _WIN32

#include "common/rumble_mixer.hpp"
#include "common/types.hpp"

#include <functional>
#include <set>
#include <string>

namespace grip {

class VigemXboxPad {
public:
    VigemXboxPad() = default;
    ~VigemXboxPad();

    VigemXboxPad(const VigemXboxPad&) = delete;
    VigemXboxPad& operator=(const VigemXboxPad&) = delete;

    bool create(std::function<void(uint8_t heavy, uint8_t light)> on_rumble);
    void destroy();
    bool is_ready() const { return ready_; }
    void emit_state(const VirtualGamepadState& state);

private:
    void* client_ = nullptr;
    void* target_ = nullptr;
    bool ready_ = false;
    std::function<void(uint8_t, uint8_t)> on_rumble_;
};

class WinVirtualKeyboard {
public:
    void set_held_keys(const std::set<int>& keys);
    void release_all();

private:
    void send_key(int evdev_code, bool down);
    std::set<int> held_;
};

// Whitelists this process and session-hides the raw SCUF gamepad instance.
// Returns false when HidHide is not installed. Does not change the persistent blacklist.
bool hidhide_cloak_gamepad(const std::string& instance_id);
void hidhide_clear_session();
bool hidhide_driver_present();
bool vigem_bus_present();

}  // namespace grip

#endif
