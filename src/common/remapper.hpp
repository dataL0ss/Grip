#pragma once

#include "common/profile.hpp"
#include "common/types.hpp"

#include <chrono>
#include <cstdint>
#include <set>
#include <vector>

namespace grip {

enum class DaemonAction : uint8_t {
    ProfileCycle,
    AudioMute,
    MicMute,
    VolumeUp,
    VolumeDown,
};

struct RemapOutput {
    VirtualGamepadState gamepad;
    std::set<int> held_keys;           // Linux EV_KEY codes currently held on virtual keyboard
    std::vector<DaemonAction> actions; // Edge-triggered daemon actions (profile cycle, mute, etc.)
    bool shift_active = false;
    bool sniper_active = false;
};

class RemapEngine {
public:
    using Clock = std::chrono::steady_clock;

    void set_profile(const Profile& profile);
    void set_calibration(const StickCalibration& cal);
    void reset();

    // Processes one raw controller state frame into virtual gamepad, held keyboard keys, and edge actions.
    RemapOutput process(const RawControllerState& raw, Clock::time_point now = Clock::now());

    // Advances scheduled macro steps even if no new HID packet arrived.
    RemapOutput tick_macros(Clock::time_point now = Clock::now());

private:
    struct ActiveMacro {
        std::vector<MacroStep> steps;
        size_t index = 0;
        Clock::time_point next_at{};
        std::set<int> held_keys;
        uint64_t held_gamepad = 0;
    };

    void apply_gamepad_target(Button b, VirtualGamepadState& gp) const;
    void parse_key_combo(const std::string& combo, std::set<int>& out) const;
    void advance_macros(Clock::time_point now);

    Profile profile_ = make_default_profile();
    StickCalibration calibration_{};
    uint64_t prev_buttons_ = 0;
    RawControllerState last_raw_{};
    std::vector<ActiveMacro> active_macros_;
};

}  // namespace grip
