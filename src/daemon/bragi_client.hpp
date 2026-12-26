#pragma once

#include "common/types.hpp"

#include <array>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace grip {

class BragiClient {
public:
    static constexpr uint8_t kLinkDirect = 0x08;         // Wired controller OR Slipstream dongle
    static constexpr uint8_t kLinkWirelessChild = 0x09;  // Wireless controller via dongle

    BragiClient() = default;
    ~BragiClient();

    BragiClient(const BragiClient&) = delete;
    BragiClient& operator=(const BragiClient&) = delete;

    bool open(const std::string& hidraw_path, TransportKind transport);
    void close();
#ifndef _WIN32
    bool is_open() const { return fd_ >= 0; }
    int fd() const { return fd_; }
#else
    bool is_open() const { return handle_ != nullptr; }
#endif

    // Drains pending async packets (Report 0x03 extra keys & Report 0x11 consumer keys).
    void poll_async_events();
    bool has_queued_events() const {
        return !queued_key_events_.empty() || !queued_consumer_events_.empty();
    }
    std::vector<std::array<uint8_t, 64>> take_key_events();
    std::vector<uint8_t> take_consumer_events();

    // Safe read-only telemetry queries.
    std::optional<std::string> read_controller_firmware();
    std::optional<std::string> read_dongle_firmware();
    std::optional<std::pair<int, ChargeState>> read_battery();
    std::optional<bool> read_eco_mode();
    std::optional<int> read_sleep_minutes();
    std::optional<uint8_t> read_mode();

    // Mode & control commands.
    bool set_software_mode();
    bool set_hardware_mode();
    bool send_keepalive();
    bool set_eco_mode(bool enabled, bool in_software_mode);
    bool set_sleep_minutes(int minutes, bool in_software_mode);
    bool open_rgb_endpoint();
    bool write_rgb_solid(uint8_t r, uint8_t g, uint8_t b, int brightness_pct);
    bool write_rgb_leds(const std::array<std::array<uint8_t, 3>, 9>& leds, int brightness_pct,
                        bool set_hw_brightness = true);

private:
    std::optional<std::array<uint8_t, 64>> request(uint8_t target, const std::vector<uint8_t>& body,
                                                   int timeout_ms = 350);
    std::optional<uint8_t> get_u8(uint8_t target, uint8_t prop);
    bool set_u8(uint8_t target, uint8_t prop, uint8_t val);

    // Writes one report. Linux writes exactly n bytes. Windows pads to OutputReportByteLength.
    bool io_write(const uint8_t* data, size_t n);
    // Returns bytes read, 0 on timeout, or -1 on a hard I/O error.
    int io_read(uint8_t* buf, size_t cap, int timeout_ms);

#ifndef _WIN32
    int fd_ = -1;
#else
    void* handle_ = nullptr;
    void* read_event_ = nullptr;
    uint16_t input_len_ = 64;
    uint16_t output_len_ = 64;
#endif
    TransportKind transport_ = TransportKind::None;
    uint8_t controller_link_ = kLinkDirect;
    bool rgb_open_ = false;
    std::deque<std::array<uint8_t, 64>> queued_key_events_;
    std::deque<uint8_t> queued_consumer_events_;
};

}  // namespace grip
