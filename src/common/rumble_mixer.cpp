#include "common/rumble_mixer.hpp"

#include <algorithm>
#include <cmath>

namespace grip {

std::array<uint8_t, kRumblePacketLen> build_rumble_packet(uint8_t heavy, uint8_t light) {
    return {
        kRumbleReportId,
        0x00,
        0x6a,
        0x09,
        0x00,
        0x03,
        0x00,
        0x00,
        heavy,
        light,
        0x10,
        0x00,
        0xeb,
    };
}

void RumbleMixer::set_gains(float master_gain, float heavy_gain, float light_gain,
                            uint16_t min_pulse_ms) {
    master_gain_ = std::clamp(master_gain, 0.0f, 3.0f);
    heavy_gain_ = std::clamp(heavy_gain, 0.0f, 2.0f);
    light_gain_ = std::clamp(light_gain, 0.0f, 2.0f);
    min_pulse_ms_ = min_pulse_ms;
}

void RumbleMixer::upload(int effect_id, const RumbleEffect& effect) {
    effects_[effect_id] = effect;
}

void RumbleMixer::erase(int effect_id) {
    effects_.erase(effect_id);
    playing_.erase(effect_id);
}

void RumbleMixer::play(int effect_id, int repeat_count, Clock::time_point now) {
    auto it = effects_.find(effect_id);
    if (it == effects_.end() || repeat_count <= 0) {
        playing_.erase(effect_id);
        return;
    }
    const auto& eff = it->second;
    if (eff.length_ms == 0) {
        playing_[effect_id] = Playing{false, {}};
        return;
    }
    uint32_t single_ms = std::max<uint32_t>(eff.length_ms, min_pulse_ms_);
    constexpr uint64_t kMaxDurationMs = 86'400'000ULL;
    uint64_t total_ms = static_cast<uint64_t>(single_ms) * static_cast<uint64_t>(repeat_count);
    total_ms = std::min(total_ms, kMaxDurationMs);
    playing_[effect_id] = Playing{true, now + std::chrono::milliseconds(static_cast<int64_t>(total_ms))};
}

void RumbleMixer::stop_all() {
    playing_.clear();
}

std::pair<uint8_t, uint8_t> RumbleMixer::sample(Clock::time_point now) {
    for (auto it = playing_.begin(); it != playing_.end();) {
        if (it->second.has_end && now >= it->second.end) {
            it = playing_.erase(it);
        } else {
            ++it;
        }
    }

    uint16_t max_strong = 0;
    uint16_t max_weak = 0;
    for (const auto& [id, _] : playing_) {
        auto it = effects_.find(id);
        if (it != effects_.end()) {
            max_strong = std::max(max_strong, it->second.strong);
            max_weak = std::max(max_weak, it->second.weak);
        }
    }

    auto scale = [](uint16_t v, float g) -> uint8_t {
        float out = (static_cast<float>(v) / 65535.0f) * 255.0f * g;
        return static_cast<uint8_t>(std::clamp<long>(std::lround(out), 0, 255));
    };

    return {scale(max_strong, master_gain_ * heavy_gain_),
            scale(max_weak, master_gain_ * light_gain_)};
}

}  // namespace grip
