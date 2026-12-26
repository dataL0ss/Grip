#include "common/analog_math.hpp"

#include <algorithm>
#include <cmath>

namespace grip {

namespace {

float clamp01(float v) {
    return std::clamp(v, 0.0f, 1.0f);
}

float apply_deadzone_1d(float v, float inner, float outer) {
    float a = std::fabs(v);
    float max_r = std::max(0.05f, 1.0f - outer);
    if (a <= inner) return 0.0f;
    if (a >= max_r) return v < 0.0f ? -1.0f : 1.0f;
    float norm = (a - inner) / (max_r - inner);
    return v < 0.0f ? -norm : norm;
}

int16_t to_s16(float v) {
    float clamped = std::clamp(v, -1.0f, 1.0f);
    if (clamped >= 0.0f) {
        return static_cast<int16_t>(std::lround(clamped * 32767.0f));
    }
    return static_cast<int16_t>(std::lround(clamped * 32768.0f));
}

}  // namespace

std::array<CurvePoint, 6> curve_for_preset(std::string_view preset) {
    if (preset == "dynamic") {
        // S-curve: gentle micro-aim center, fast mid-range snap
        return {{{0.0f, 0.0f}, {0.2f, 0.12f}, {0.4f, 0.30f}, {0.6f, 0.58f}, {0.8f, 0.85f}, {1.0f, 1.0f}}};
    }
    if (preset == "precision") {
        // Convex-down fine aim curve for FPS micro-corrections
        return {{{0.0f, 0.0f}, {0.2f, 0.08f}, {0.4f, 0.20f}, {0.6f, 0.38f}, {0.8f, 0.65f}, {1.0f, 1.0f}}};
    }
    if (preset == "aggressive") {
        // Instant ramp for fast movement/strafe responsiveness
        return {{{0.0f, 0.0f}, {0.2f, 0.35f}, {0.4f, 0.60f}, {0.6f, 0.80f}, {0.8f, 0.93f}, {1.0f, 1.0f}}};
    }
    return {{{0.0f, 0.0f}, {0.2f, 0.2f}, {0.4f, 0.4f}, {0.6f, 0.6f}, {0.8f, 0.8f}, {1.0f, 1.0f}}};
}

float evaluate_curve(const std::array<CurvePoint, 6>& curve, float r) {
    r = clamp01(r);
    if (r <= curve.front().x) return clamp01(curve.front().y);
    if (r >= curve.back().x) return clamp01(curve.back().y);

    for (size_t i = 0; i + 1 < curve.size(); ++i) {
        float x0 = curve[i].x;
        float x1 = curve[i + 1].x;
        if (r >= x0 && r <= x1) {
            float span = x1 - x0;
            if (span <= 1e-6f) return clamp01(curve[i + 1].y);
            float t = (r - x0) / span;
            return clamp01(curve[i].y + t * (curve[i + 1].y - curve[i].y));
        }
    }
    return r;
}

std::pair<int16_t, int16_t> process_stick(int16_t raw_x, int16_t raw_y, bool is_right_stick,
                                          const StickCalibration& cal, const StickTuning& tuning,
                                          float sensitivity_scale) {
    int16_t cx = is_right_stick ? cal.rx_center : cal.lx_center;
    int16_t cy = is_right_stick ? cal.ry_center : cal.ly_center;
    float sx_neg = is_right_stick ? cal.rx_scale_neg : cal.lx_scale_neg;
    float sx_pos = is_right_stick ? cal.rx_scale_pos : cal.lx_scale_pos;
    float sy_neg = is_right_stick ? cal.ry_scale_neg : cal.ly_scale_neg;
    float sy_pos = is_right_stick ? cal.ry_scale_pos : cal.ly_scale_pos;

    float dx = static_cast<float>(static_cast<int32_t>(raw_x) - static_cast<int32_t>(cx));
    float dy = static_cast<float>(static_cast<int32_t>(raw_y) - static_cast<int32_t>(cy));

    float nx = (dx >= 0.0f) ? (dx / 32767.0f) * sx_pos : (dx / 32768.0f) * sx_neg;
    float ny = (dy >= 0.0f) ? (dy / 32767.0f) * sy_pos : (dy / 32768.0f) * sy_neg;
    nx = std::clamp(nx, -1.0f, 1.0f);
    ny = std::clamp(ny, -1.0f, 1.0f);

    float inner = std::clamp(tuning.inner_deadzone, 0.0f, 0.49f);
    float outer = std::clamp(tuning.outer_deadzone, 0.0f, 0.45f);
    float ox = 0.0f;
    float oy = 0.0f;

    if (tuning.mode == DeadzoneMode::Axial) {
        float ax = apply_deadzone_1d(nx, inner, outer);
        float ay = apply_deadzone_1d(ny, inner, outer);
        ox = std::copysign(evaluate_curve(tuning.curve, std::fabs(ax)), ax);
        oy = std::copysign(evaluate_curve(tuning.curve, std::fabs(ay)), ay);
    } else {
        float mag = std::hypot(nx, ny);
        float max_r = std::max(0.05f, 1.0f - outer);
        if (mag > inner) {
            float norm = clamp01((mag - inner) / (max_r - inner));
            float curved = evaluate_curve(tuning.curve, norm);
            ox = (nx / mag) * curved;
            oy = (ny / mag) * curved;
        }
    }

    if (tuning.invert_y) {
        oy = -oy;
    }

    float scale = std::clamp(sensitivity_scale, 0.05f, 2.0f);
    ox = std::clamp(ox * scale, -1.0f, 1.0f);
    oy = std::clamp(oy * scale, -1.0f, 1.0f);

    return {to_s16(ox), to_s16(oy)};
}

uint8_t process_trigger(uint16_t raw, const TriggerTuning& tuning, uint16_t cal_min,
                        uint16_t cal_max) {
    uint16_t lo = std::min<uint16_t>(cal_min, 900);
    uint16_t hi = std::max<uint16_t>(cal_max, static_cast<uint16_t>(lo + 100));
    float norm = clamp01(static_cast<float>(static_cast<int32_t>(raw) - static_cast<int32_t>(lo)) /
                         static_cast<float>(hi - lo));
    float inner = std::clamp(tuning.inner_deadzone, 0.0f, 0.49f);
    float outer = std::clamp(tuning.outer_deadzone, 0.0f, 0.45f);
    if (norm <= inner) return 0;

    if (tuning.hair_trigger) {
        float thresh = std::clamp(tuning.hair_threshold, inner, 0.95f);
        return (norm >= thresh) ? 255 : 0;
    }

    float max_r = std::max(inner + 0.05f, 1.0f - outer);
    float scaled = clamp01((norm - inner) / (max_r - inner));
    return static_cast<uint8_t>(std::lround(scaled * 255.0f));
}

}  // namespace grip
