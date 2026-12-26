#pragma once

#include "common/types.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace grip {

constexpr uint16_t kCorsairVid = 0x1b1c;
constexpr uint16_t kPidWired = 0x3a05;
constexpr uint16_t kPidChargingOnly = 0x3a06;
constexpr uint16_t kPidWirelessActive = 0x3a08;
constexpr uint16_t kPidWirelessIdle = 0x3a09;

struct DiscoveredController {
    TransportKind transport = TransportKind::None;
    uint16_t vid = 0;
    uint16_t pid = 0;
    std::string gamepad_hidraw;  // Interface 3 (Report 0x06 input, Report 0x09 rumble)
    std::string bragi_hidraw;    // Interface 4 (Corsair Bragi 0xFF42 commands + 0x03 events)
    std::string usb_parent;
    std::string product_name;
};

struct DiscoverySnapshot {
    std::optional<DiscoveredController> active;  // Wired preferred if both plugged, else Wireless
    bool dongle_idle_present = false;
};

// Scans /sys/class/hidraw for SCUF Envision Pro V2 wired (3a05), wireless active (3a08),
// and wireless idle dongle (3a09).
DiscoverySnapshot discover_scuf_v2();

// Finds the ALSA card index for the SCUF Envision USB audio interface (if present).
std::optional<int> find_scuf_alsa_card();

}  // namespace grip
