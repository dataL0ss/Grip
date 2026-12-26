#pragma once

#include "common/rumble_mixer.hpp"
#include "common/types.hpp"

#include <set>

namespace grip {

class VirtualXboxPad {
public:
    VirtualXboxPad() = default;
    ~VirtualXboxPad();

    VirtualXboxPad(const VirtualXboxPad&) = delete;
    VirtualXboxPad& operator=(const VirtualXboxPad&) = delete;

    bool create();
    void destroy();
    bool is_open() const { return fd_ >= 0; }
    int fd() const { return fd_; }

    void emit_state(const VirtualGamepadState& state);

    // Drains pending EV_UINPUT (FF upload/erase) and EV_FF (rumble play/stop) events.
    void handle_ff_events(RumbleMixer& mixer);

private:
    void write_event(uint16_t type, uint16_t code, int32_t value);

    int fd_ = -1;
    VirtualGamepadState last_{};
    bool has_last_ = false;
};

class VirtualKeyboard {
public:
    VirtualKeyboard() = default;
    ~VirtualKeyboard();

    VirtualKeyboard(const VirtualKeyboard&) = delete;
    VirtualKeyboard& operator=(const VirtualKeyboard&) = delete;

    bool create();
    void destroy();
    bool is_open() const { return fd_ >= 0; }

    void set_held_keys(const std::set<int>& keys);
    void release_all();

private:
    void write_event(uint16_t type, uint16_t code, int32_t value);

    int fd_ = -1;
    std::set<int> held_;
};

}  // namespace grip
