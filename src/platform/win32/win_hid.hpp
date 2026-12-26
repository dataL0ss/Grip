#pragma once

#ifdef _WIN32

#include "common/types.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace grip {

struct WinHidCollection {
    std::string path_utf8;
    std::string instance_id;
    std::string parent_id;
    uint16_t vid = 0;
    uint16_t pid = 0;
    uint16_t usage_page = 0;
    uint16_t usage = 0;
};

struct WinControllerPaths {
    TransportKind transport = TransportKind::None;
    uint16_t vid = 0;
    uint16_t pid = 0;
    std::string gamepad_path;
    std::string bragi_path;
    std::string consumer_path;
    std::string gamepad_instance_id;
};

struct WinDiscovery {
    std::optional<WinControllerPaths> active;
    bool dongle_idle_present = false;
};

// Enumerates present HID collections for 1b1c:3a05 / 3a08 / 3a09. Skips charging-only 3a06.
WinDiscovery discover_win_controllers();

class WinHotplug {
public:
    explicit WinHotplug(std::function<void()> on_change);
    ~WinHotplug();

    WinHotplug(const WinHotplug&) = delete;
    WinHotplug& operator=(const WinHotplug&) = delete;

private:
    void* notify_ = nullptr;
    std::function<void()> on_change_;
};

// Overlapped HID read/write. Writes are padded to OutputReportByteLength.
class WinHidDevice {
public:
    WinHidDevice() = default;
    ~WinHidDevice();

    WinHidDevice(const WinHidDevice&) = delete;
    WinHidDevice& operator=(const WinHidDevice&) = delete;

    bool open(const std::string& path_utf8);
    void close();
    bool is_open() const { return handle_ != nullptr; }

    bool write_report(const uint8_t* data, size_t n);
    // timeout_ms 0 polls. Returns bytes, 0 on timeout, -1 on disconnect.
    int read_report(uint8_t* buf, size_t cap, int timeout_ms);

private:
    void* handle_ = nullptr;
    void* event_ = nullptr;
    uint16_t input_len_ = 64;
    uint16_t output_len_ = 64;
};

}  // namespace grip

#endif
