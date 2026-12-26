#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <unordered_map>
#include <utility>

namespace grip {

constexpr uint8_t kRumbleReportId = 0x09;
constexpr size_t kRumblePacketLen = 13;

struct RumbleEffect {
    uint16_t strong = 0;     // 0..65535 (heavy low-frequency motor)
    uint16_t weak = 0;       // 0..65535 (light high-frequency motor)
    uint16_t length_ms = 0;  // 0 = play until stopped
};

// Builds the 13-byte SCUF Envision V2 Output Report 0x09 rumble packet.
std::array<uint8_t, kRumblePacketLen> build_rumble_packet(uint8_t heavy, uint8_t light);

// Mixes active Linux FF_RUMBLE effects into per-motor 0..255 levels.
class RumbleMixer {
public:
    using Clock = std::chrono::steady_clock;

    void set_gains(float master_gain, float heavy_gain, float light_gain, uint16_t min_pulse_ms = 0);
    void upload(int effect_id, const RumbleEffect& effect);
    void erase(int effect_id);
    void play(int effect_id, int repeat_count, Clock::time_point now = Clock::now());
    void stop_all();

    // Returns (heavy, light) motor levels in [0..255], expiring finished effects.
    std::pair<uint8_t, uint8_t> sample(Clock::time_point now = Clock::now());

private:
    struct Playing {
        bool has_end = false;
        Clock::time_point end{};
    };

    float master_gain_ = 1.0f;
    float heavy_gain_ = 1.0f;
    float light_gain_ = 1.0f;
    uint16_t min_pulse_ms_ = 0;
    std::unordered_map<int, RumbleEffect> effects_;
    std::unordered_map<int, Playing> playing_;
};

}  // namespace grip
