#pragma once

#include "common/types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace grip {

constexpr uint8_t kGamepadReportId = 0x06;
constexpr size_t kGamepadReportLen = 16;

constexpr uint8_t kBragiEventReportId = 0x03;
constexpr uint8_t kBragiKeyEventType = 0x02;

// Decodes the 16-byte Interface 3 gamepad input report (Report ID 0x06).
std::optional<RawControllerState> decode_gamepad_report(const uint8_t* data, size_t len);

// Decodes the 64-byte Interface 4 Bragi async key event report (Report ID 0x03, type 0x02).
// Returns the extra-buttons bitmask mapped into grip::Button bits, or nullopt if not a key event.
std::optional<uint64_t> decode_bragi_key_event(const uint8_t* data, size_t len);

// Suppresses duplicate normal buttons injected by the controller's onboard hardware profile
// when a paddle or SAX button is pressed in Hardware Mode.
class HardwareDecopier {
public:
    RawControllerState apply(const RawControllerState& raw);
    void reset();

private:
    uint64_t prev_buttons_ = 0;
    std::array<uint64_t, kButtonCount> copied_masks_{};
};

}  // namespace grip
