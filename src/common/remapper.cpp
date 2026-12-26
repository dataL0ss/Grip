#include "common/remapper.hpp"
#include "common/analog_math.hpp"

#include <algorithm>
#include <sstream>

namespace grip {

namespace {

constexpr std::array<std::pair<Button, uint32_t>, 11> kXboxBitMap = {{
    {Button::A, 1u << 0},
    {Button::B, 1u << 1},
    {Button::X, 1u << 2},
    {Button::Y, 1u << 3},
    {Button::LB, 1u << 4},
    {Button::RB, 1u << 5},
    {Button::View, 1u << 6},
    {Button::Menu, 1u << 7},
    {Button::Home, 1u << 8},
    {Button::LS, 1u << 9},
    {Button::RS, 1u << 10},
}};

}  // namespace

void RemapEngine::set_profile(const Profile& profile) {
    profile_ = profile;
    active_macros_.clear();
}

void RemapEngine::set_calibration(const StickCalibration& cal) {
    calibration_ = cal;
}

void RemapEngine::reset() {
    prev_buttons_ = 0;
    last_raw_ = {};
    active_macros_.clear();
}

void RemapEngine::apply_gamepad_target(Button b, VirtualGamepadState& gp) const {
    if (b == Button::DpadUp) { gp.hat_y = -1; return; }
    if (b == Button::DpadDown) { gp.hat_y = 1; return; }
    if (b == Button::DpadLeft) { gp.hat_x = -1; return; }
    if (b == Button::DpadRight) { gp.hat_x = 1; return; }
    for (auto [btn, mask] : kXboxBitMap) {
        if (btn == b) {
            gp.xbox_buttons |= mask;
            return;
        }
    }
}

void RemapEngine::parse_key_combo(const std::string& combo, std::set<int>& out) const {
    std::stringstream ss(combo);
    std::string token;
    while (std::getline(ss, token, '+')) {
        if (token.empty()) continue;
        int code = evdev_key_from_name(token);
        if (code > 0) out.insert(code);
    }
}

void RemapEngine::advance_macros(Clock::time_point now) {
    for (auto it = active_macros_.begin(); it != active_macros_.end();) {
        std::set<int> touched_keys;
        uint64_t touched_gamepad = 0;
        while (it->index < it->steps.size() && now >= it->next_at) {
            const auto& step = it->steps[it->index];
            Button gp_btn;
            if (button_from_name(step.key, gp_btn) && !is_extra_button(gp_btn)) {
                const uint64_t bit = button_bit(gp_btn);
                if ((touched_gamepad & bit) != 0) {
                    it->next_at = now + std::chrono::milliseconds(1);
                    break;
                }
                touched_gamepad |= bit;
                if (step.press) it->held_gamepad |= bit;
                else it->held_gamepad &= ~bit;
            } else {
                int code = evdev_key_from_name(step.key);
                if (code > 0) {
                    if (touched_keys.count(code) != 0) {
                        it->next_at = now + std::chrono::milliseconds(1);
                        break;
                    }
                    touched_keys.insert(code);
                    if (step.press) it->held_keys.insert(code);
                    else it->held_keys.erase(code);
                }
            }
            const uint32_t delay_ms = std::min<uint32_t>(step.delay_ms, 60000u);
            it->next_at = now + std::chrono::milliseconds(delay_ms);
            ++it->index;
        }
        if (it->index >= it->steps.size() && now >= it->next_at) {
            it = active_macros_.erase(it);
        } else {
            ++it;
        }
    }
}

RemapOutput RemapEngine::process(const RawControllerState& raw, Clock::time_point now) {
    last_raw_ = raw;
    advance_macros(now);

    RemapOutput out;
    const uint64_t newly_pressed = raw.buttons & ~prev_buttons_;

    // Pass 1: Determine whether Shift or Sniper modifiers are held in Base bindings
    for (size_t i = 0; i < kButtonCount; ++i) {
        auto btn = static_cast<Button>(i);
        if (!raw.pressed(btn)) continue;
        auto it = profile_.bindings.find(std::string(button_name(btn)));
        if (it == profile_.bindings.end()) continue;
        if (it->second.kind == BindingKind::ShiftModifier) out.shift_active = true;
        if (it->second.kind == BindingKind::SniperMode) out.sniper_active = true;
    }

    // Pass 2: Evaluate active bindings (Shift layer overrides Base layer when Shift is held)
    for (size_t i = 0; i < kButtonCount; ++i) {
        auto btn = static_cast<Button>(i);
        const bool is_down = raw.pressed(btn);
        const bool is_edge = (newly_pressed & button_bit(btn)) != 0;
        if (!is_down) continue;

        const std::string name(button_name(btn));
        const Binding* binding = nullptr;
        if (out.shift_active) {
            auto sit = profile_.shift_bindings.find(name);
            if (sit != profile_.shift_bindings.end() && sit->second.kind != BindingKind::None) {
                binding = &sit->second;
            }
        }
        if (!binding) {
            auto bit = profile_.bindings.find(name);
            if (bit != profile_.bindings.end()) {
                binding = &bit->second;
            }
        }

        if (!binding) {
            // Standard Xbox buttons pass through directly if unmapped
            if (!is_extra_button(btn) && btn != Button::Profile &&
                btn != Button::AudioMute && btn != Button::MicMute) {
                apply_gamepad_target(btn, out.gamepad);
            }
            continue;
        }

        switch (binding->kind) {
            case BindingKind::None:
                break;
            case BindingKind::Gamepad: {
                Button target_btn;
                if (button_from_name(binding->target, target_btn)) {
                    apply_gamepad_target(target_btn, out.gamepad);
                }
                break;
            }
            case BindingKind::Keyboard:
                parse_key_combo(binding->target, out.held_keys);
                break;
            case BindingKind::Macro:
                if (is_edge && !binding->macro.empty() && active_macros_.size() < 16) {
                    active_macros_.push_back(ActiveMacro{binding->macro, 0, now, {}, 0});
                    advance_macros(now);
                }
                break;
            case BindingKind::ShiftModifier:
            case BindingKind::SniperMode:
                break;
            case BindingKind::ProfileCycle:
                if (is_edge) out.actions.push_back(DaemonAction::ProfileCycle);
                break;
            case BindingKind::AudioMute:
                if (is_edge) out.actions.push_back(DaemonAction::AudioMute);
                break;
            case BindingKind::MicMute:
                if (is_edge) out.actions.push_back(DaemonAction::MicMute);
                break;
            case BindingKind::VolumeUp:
                if (is_edge) out.actions.push_back(DaemonAction::VolumeUp);
                break;
            case BindingKind::VolumeDown:
                if (is_edge) out.actions.push_back(DaemonAction::VolumeDown);
                break;
        }
    }

    // Merge active macro holds (per-macro ownership naturally refcounts overlaps)
    uint64_t macro_gamepad = 0;
    for (const auto& m : active_macros_) {
        out.held_keys.insert(m.held_keys.begin(), m.held_keys.end());
        macro_gamepad |= m.held_gamepad;
    }
    for (size_t i = 0; i < kButtonCount; ++i) {
        if ((macro_gamepad >> i) & 1u) {
            apply_gamepad_target(static_cast<Button>(i), out.gamepad);
        }
    }

    // Process Hall Effect sticks & triggers
    auto [lx, ly] = process_stick(raw.lx, raw.ly, false, calibration_, profile_.left_stick, 1.0f);
    float r_scale = out.sniper_active ? profile_.sniper_scale : 1.0f;
    auto [rx, ry] = process_stick(raw.rx, raw.ry, true, calibration_, profile_.right_stick, r_scale);
    out.gamepad.lx = lx;
    out.gamepad.ly = ly;
    out.gamepad.rx = rx;
    out.gamepad.ry = ry;
    out.gamepad.lt = process_trigger(raw.lt, profile_.left_trigger, calibration_.lt_min, calibration_.lt_max);
    out.gamepad.rt = process_trigger(raw.rt, profile_.right_trigger, calibration_.rt_min, calibration_.rt_max);

    prev_buttons_ = raw.buttons;
    return out;
}

RemapOutput RemapEngine::tick_macros(Clock::time_point now) {
    return process(last_raw_, now);
}

}  // namespace grip
