#include "daemon/bragi_client.hpp"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#else
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <hidsdi.h>
#include <hidpi.h>
#endif

namespace grip {

namespace {

constexpr uint8_t kOutReportId = 0x02;
constexpr uint8_t kInReplyId = 0x01;
constexpr uint8_t kInEventId = 0x03;
constexpr uint8_t kInConsumerId = 0x11;

constexpr uint8_t kCmdSetProp = 0x01;
constexpr uint8_t kCmdGetProp = 0x02;
constexpr uint8_t kCmdWriteHandle = 0x06;
constexpr uint8_t kCmdOpenHandle = 0x0d;
constexpr uint8_t kCmdKeepalive = 0x12;

constexpr uint8_t kPropBrightness = 0x02;
constexpr uint8_t kPropMode = 0x03;
constexpr uint8_t kPropEco = 0x0b;
constexpr uint8_t kPropSleepOn = 0x0d;
constexpr uint8_t kPropSleepMs = 0x0e;
constexpr uint8_t kPropBattery = 0x0f;
constexpr uint8_t kPropCharge = 0x10;
constexpr uint8_t kPropFirmware = 0x13;

constexpr uint8_t kModeHardware = 0x01;
constexpr uint8_t kModeSoftware = 0x02;
constexpr size_t kLedCount = 9;

}  // namespace

BragiClient::~BragiClient() {
    close();
}

bool BragiClient::io_write(const uint8_t* data, size_t n) {
    if (!is_open() || n == 0) return false;
#ifndef _WIN32
    ssize_t w = -1;
    do {
        w = ::write(fd_, data, n);
    } while (w < 0 && errno == EINTR);
    return w == static_cast<ssize_t>(n);
#else
    std::vector<uint8_t> padded(std::max<size_t>(n, output_len_), 0);
    std::memcpy(padded.data(), data, n);
    OVERLAPPED ov{};
    ov.hEvent = read_event_;
    ResetEvent(static_cast<HANDLE>(read_event_));
    DWORD wrote = 0;
    if (!WriteFile(static_cast<HANDLE>(handle_), padded.data(), static_cast<DWORD>(padded.size()), &wrote, &ov)) {
        if (GetLastError() != ERROR_IO_PENDING) return false;
        if (WaitForSingleObject(static_cast<HANDLE>(read_event_), 250) != WAIT_OBJECT_0) {
            CancelIoEx(static_cast<HANDLE>(handle_), &ov);
            WaitForSingleObject(static_cast<HANDLE>(read_event_), INFINITE);
            return false;
        }
        if (!GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &wrote, FALSE)) return false;
    }
    return wrote == padded.size();
#endif
}

int BragiClient::io_read(uint8_t* buf, size_t cap, int timeout_ms) {
    if (!is_open()) return -1;
#ifndef _WIN32
    pollfd pfd{fd_, POLLIN, 0};
    int rc = ::poll(&pfd, 1, timeout_ms);
    if (rc < 0) {
        if (errno == EINTR) return 0;
        return -1;
    }
    if (rc == 0) return 0;
    if ((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) && !(pfd.revents & POLLIN)) return -1;
    ssize_t r = ::read(fd_, buf, cap);
    if (r < 0) {
        if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) return 0;
        return -1;
    }
    if (r == 0) return -1;
    return static_cast<int>(r);
#else
    OVERLAPPED ov{};
    ov.hEvent = read_event_;
    ResetEvent(static_cast<HANDLE>(read_event_));
    const DWORD to_read = static_cast<DWORD>(std::min<size_t>(cap, input_len_ == 0 ? cap : input_len_));
    DWORD got = 0;
    if (!ReadFile(static_cast<HANDLE>(handle_), buf, to_read, &got, &ov)) {
        if (GetLastError() != ERROR_IO_PENDING) return -1;
        const DWORD wait_ms = timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms);
        if (WaitForSingleObject(static_cast<HANDLE>(read_event_), wait_ms) != WAIT_OBJECT_0) {
            CancelIoEx(static_cast<HANDLE>(handle_), &ov);
            WaitForSingleObject(static_cast<HANDLE>(read_event_), INFINITE);
            return 0;
        }
        if (!GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &got, FALSE)) return -1;
    }
    return static_cast<int>(got);
#endif
}

bool BragiClient::open(const std::string& hidraw_path, TransportKind transport) {
    close();
    if (hidraw_path.empty()) return false;
#ifndef _WIN32
    fd_ = ::open(hidraw_path.c_str(), O_RDWR | O_NONBLOCK);
    if (fd_ < 0) return false;
#else
    const int wide_chars = MultiByteToWideChar(CP_UTF8, 0, hidraw_path.c_str(), -1, nullptr, 0);
    if (wide_chars <= 0) return false;
    std::wstring wide(static_cast<size_t>(wide_chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, hidraw_path.c_str(), -1, wide.data(), wide_chars);
    if (!wide.empty() && wide.back() == L'\0') wide.pop_back();
    HANDLE handle = CreateFileW(wide.c_str(), GENERIC_READ | GENERIC_WRITE,
                                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!event) {
        CloseHandle(handle);
        return false;
    }
    handle_ = handle;
    read_event_ = event;
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    if (HidD_GetPreparsedData(handle, &preparsed)) {
        HIDP_CAPS caps{};
        if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
            if (caps.InputReportByteLength > 0) input_len_ = caps.InputReportByteLength;
            if (caps.OutputReportByteLength > 0) output_len_ = caps.OutputReportByteLength;
        }
        HidD_FreePreparsedData(preparsed);
    }
#endif
    transport_ = transport;
    controller_link_ = (transport == TransportKind::Wireless) ? kLinkWirelessChild : kLinkDirect;
    rgb_open_ = false;
    return true;
}

void BragiClient::close() {
#ifndef _WIN32
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
#else
    if (handle_) {
        CancelIoEx(static_cast<HANDLE>(handle_), nullptr);
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
    if (read_event_) {
        CloseHandle(static_cast<HANDLE>(read_event_));
        read_event_ = nullptr;
    }
    input_len_ = 64;
    output_len_ = 64;
#endif
    rgb_open_ = false;
    queued_key_events_.clear();
    queued_consumer_events_.clear();
}

void BragiClient::poll_async_events() {
    if (!is_open()) return;
    while (true) {
        std::array<uint8_t, 64> buf{};
        const int n = io_read(buf.data(), buf.size(), 0);
        if (n < 0) break;
        if (n == 0) break;
        if (buf[0] == kInEventId && n >= 7) {
            queued_key_events_.push_back(buf);
        } else if (buf[0] == kInConsumerId && n >= 2) {
            queued_consumer_events_.push_back(buf[1]);
        }
    }
}

std::vector<std::array<uint8_t, 64>> BragiClient::take_key_events() {
    std::vector<std::array<uint8_t, 64>> out(queued_key_events_.begin(), queued_key_events_.end());
    queued_key_events_.clear();
    return out;
}

std::vector<uint8_t> BragiClient::take_consumer_events() {
    std::vector<uint8_t> out(queued_consumer_events_.begin(), queued_consumer_events_.end());
    queued_consumer_events_.clear();
    return out;
}

std::optional<std::array<uint8_t, 64>> BragiClient::request(uint8_t target,
                                                            const std::vector<uint8_t>& body,
                                                            int timeout_ms) {
    if (!is_open() || body.empty() || body.size() > 62) return std::nullopt;

    // Drain any stale replies while preserving async key/consumer events
    poll_async_events();

    std::array<uint8_t, 64> req{};
    req[0] = kOutReportId;
    req[1] = target;
    std::memcpy(req.data() + 2, body.data(), body.size());

    if (!io_write(req.data(), req.size())) return std::nullopt;

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                       deadline - std::chrono::steady_clock::now())
                       .count();
        if (rem <= 0) break;

        std::array<uint8_t, 64> reply{};
        const int r = io_read(reply.data(), reply.size(), static_cast<int>(std::min<long long>(rem, 50)));
        if (r < 0) return std::nullopt;
        if (r == 0) continue;

        if (reply[0] == kInEventId && r >= 7) {
            queued_key_events_.push_back(reply);
            continue;
        }
        if (reply[0] == kInConsumerId && r >= 2) {
            queued_consumer_events_.push_back(reply[1]);
            continue;
        }
        // Strict echo match prevents stale/out-of-order frames from corrupting state
        if (r >= 8 && reply[0] == kInReplyId && reply[2] == body[0]) {
            return reply;
        }
    }
    return std::nullopt;
}

std::optional<uint8_t> BragiClient::get_u8(uint8_t target, uint8_t prop) {
    auto r = request(target, {kCmdGetProp, prop, 0x00});
    if (!r || (*r)[3] != 0x00) return std::nullopt;
    return (*r)[4];
}

bool BragiClient::set_u8(uint8_t target, uint8_t prop, uint8_t val) {
    auto r = request(target, {kCmdSetProp, prop, 0x00, val});
    return r && (*r)[3] == 0x00;
}

std::optional<std::string> BragiClient::read_controller_firmware() {
    auto r = request(controller_link_, {kCmdGetProp, kPropFirmware, 0x00});
    if (!r || (*r)[3] != 0x00) return std::nullopt;
    return std::to_string((*r)[4]) + "." + std::to_string((*r)[5]) + "." + std::to_string((*r)[6]);
}

std::optional<std::string> BragiClient::read_dongle_firmware() {
    if (transport_ != TransportKind::Wireless) return std::nullopt;
    auto r = request(kLinkDirect, {kCmdGetProp, kPropFirmware, 0x00});
    if (!r || (*r)[3] != 0x00) return std::nullopt;
    return std::to_string((*r)[4]) + "." + std::to_string((*r)[5]) + "." + std::to_string((*r)[6]);
}

std::optional<std::pair<int, ChargeState>> BragiClient::read_battery() {
    auto r = request(controller_link_, {kCmdGetProp, kPropBattery, 0x00});
    if (!r || (*r)[3] != 0x00) return std::nullopt;
    uint16_t tenths = static_cast<uint16_t>((*r)[4]) | (static_cast<uint16_t>((*r)[5]) << 8);
    int pct = std::clamp(static_cast<int>(std::lround(tenths / 10.0)), 0, 100);

    ChargeState cs = ChargeState::Unknown;
    if (auto c = get_u8(controller_link_, kPropCharge)) {
        if (*c == 1) cs = ChargeState::Charging;
        else if (*c == 2) cs = ChargeState::Discharging;
        else if (*c == 3) cs = ChargeState::Full;
    }
    return std::make_pair(pct, cs);
}

std::optional<bool> BragiClient::read_eco_mode() {
    auto v = get_u8(controller_link_, kPropEco);
    if (!v) return std::nullopt;
    return *v != 0;
}

std::optional<int> BragiClient::read_sleep_minutes() {
    auto on = get_u8(controller_link_, kPropSleepOn);
    if (!on) return std::nullopt;
    if (*on == 0) return 0;
    auto r = request(controller_link_, {kCmdGetProp, kPropSleepMs, 0x00});
    if (!r || (*r)[3] != 0x00) return std::nullopt;
    uint32_t ms = static_cast<uint32_t>((*r)[4]) | (static_cast<uint32_t>((*r)[5]) << 8) |
                  (static_cast<uint32_t>((*r)[6]) << 16) | (static_cast<uint32_t>((*r)[7]) << 24);
    return static_cast<int>(std::lround(ms / 60000.0));
}

std::optional<uint8_t> BragiClient::read_mode() {
    return get_u8(controller_link_, kPropMode);
}

bool BragiClient::set_software_mode() {
    rgb_open_ = false;
    return set_u8(controller_link_, kPropMode, kModeSoftware);
}

bool BragiClient::set_hardware_mode() {
    rgb_open_ = false;
    return set_u8(controller_link_, kPropMode, kModeHardware);
}

bool BragiClient::send_keepalive() {
    auto r = request(controller_link_, {kCmdKeepalive}, 200);
    return r && (*r)[3] == 0x00;
}

bool BragiClient::set_eco_mode(bool enabled, bool in_software_mode) {
    if (!in_software_mode) {
        if (!set_software_mode()) return false;
    }
    bool ok = set_u8(controller_link_, kPropEco, enabled ? 1 : 0);
    if (!in_software_mode) {
        set_hardware_mode();
    }
    return ok;
}

bool BragiClient::set_sleep_minutes(int minutes, bool in_software_mode) {
    if (!in_software_mode) {
        if (!set_software_mode()) return false;
    }
    bool ok = false;
    if (minutes <= 0) {
        ok = set_u8(controller_link_, kPropSleepOn, 0);
    } else {
        ok = set_u8(controller_link_, kPropSleepOn, 1);
        if (ok) {
            uint32_t ms = static_cast<uint32_t>(std::clamp(minutes, 1, 120)) * 60000u;
            auto r = request(controller_link_, {
                kCmdSetProp,
                kPropSleepMs,
                0x00,
                static_cast<uint8_t>(ms & 0xFF),
                static_cast<uint8_t>((ms >> 8) & 0xFF),
                static_cast<uint8_t>((ms >> 16) & 0xFF),
                static_cast<uint8_t>((ms >> 24) & 0xFF),
            });
            ok = r && (*r)[3] == 0x00;
        }
    }
    if (!in_software_mode) {
        set_hardware_mode();
    }
    return ok;
}

bool BragiClient::open_rgb_endpoint() {
    if (rgb_open_) return true;
    auto r = request(controller_link_, {kCmdOpenHandle, 0x00, 0x01});
    if (r && ((*r)[3] == 0x00 || (*r)[3] == 0x03)) {
        rgb_open_ = true;
        return true;
    }
    return false;
}

bool BragiClient::write_rgb_solid(uint8_t r, uint8_t g, uint8_t b, int brightness_pct) {
    std::array<std::array<uint8_t, 3>, 9> leds{};
    for (auto& c : leds) c = {r, g, b};
    return write_rgb_leds(leds, brightness_pct, true);
}

bool BragiClient::write_rgb_leds(const std::array<std::array<uint8_t, 3>, 9>& leds,
                                 int brightness_pct, bool set_hw_brightness) {
    int br = std::clamp(brightness_pct, 0, 100);
    if (set_hw_brightness) {
        uint16_t br1000 = static_cast<uint16_t>(br * 10);
        request(controller_link_, {
            kCmdSetProp,
            kPropBrightness,
            0x00,
            static_cast<uint8_t>(br1000 & 0xFF),
            static_cast<uint8_t>((br1000 >> 8) & 0xFF),
        });
    }

    if (!open_rgb_endpoint()) return false;

    float scale = static_cast<float>(br) / 100.0f;
    std::vector<uint8_t> payload;
    payload.reserve(6 + kLedCount * 3);
    payload.push_back(kCmdWriteHandle);
    payload.push_back(0x00);
    payload.push_back(static_cast<uint8_t>(kLedCount * 3));
    payload.push_back(0x00);
    payload.push_back(0x00);
    payload.push_back(0x00);
    // Planar layout: 9 reds, 9 greens, 9 blues; floor each channel at 1 (0 means "leave unchanged")
    for (size_t ch = 0; ch < 3; ++ch) {
        for (size_t i = 0; i < kLedCount; ++i) {
            uint8_t v = static_cast<uint8_t>(
                std::max<int>(1, static_cast<int>(std::lround(leds[i][ch] * scale))));
            payload.push_back(v);
        }
    }

    auto resp = request(controller_link_, payload);
    return resp && (*resp)[3] == 0x00;
}

}  // namespace grip
