#pragma once

#include "common/types.hpp"

#include <utility>

namespace grip {

// Returns the built-in 6-point curve for preset names: linear, dynamic, precision, aggressive.
std::array<CurvePoint, 6> curve_for_preset(std::string_view preset);

// Evaluates a 6-point piecewise-linear response curve for input r in [0, 1].
float evaluate_curve(const std::array<CurvePoint, 6>& curve, float r);

// Applies Hall Effect calibration, deadzone, response curve, Y-invert, and optional sniper scaling.
// Returns processed (x, y) in int16 range [-32768, 32767].
std::pair<int16_t, int16_t> process_stick(int16_t raw_x, int16_t raw_y, bool is_right_stick,
                                          const StickCalibration& cal, const StickTuning& tuning,
                                          float sensitivity_scale = 1.0f);

// Applies trigger calibration range, inner/outer deadzone, and optional hair-trigger snap.
// Input raw is 10-bit [0..1023]; returns standard Xbox 360 trigger [0..255].
uint8_t process_trigger(uint16_t raw, const TriggerTuning& tuning, uint16_t cal_min = 0,
                        uint16_t cal_max = 1023);

// HID and Linux evdev stick Y are positive-down. XInput sThumbLY / sThumbRY are positive-up.
// -32768 negates to 32768, which does not fit in int16, so that one value saturates at 32767.
inline int16_t xinput_thumb_y_from_hid(int16_t hid_y) {
    if (hid_y == static_cast<int16_t>(-32768)) return 32767;
    return static_cast<int16_t>(-static_cast<int32_t>(hid_y));
}

}  // namespace grip
