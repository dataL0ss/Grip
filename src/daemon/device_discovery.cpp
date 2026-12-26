#include "daemon/device_discovery.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace grip {

namespace fs = std::filesystem;

namespace {

bool read_file_bytes(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return false;
    out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !out.empty();
}

bool contains_bytes(const std::vector<uint8_t>& hay, std::initializer_list<uint8_t> needle) {
    if (hay.size() < needle.size()) return false;
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end());
    return it != hay.end();
}

struct HidrawInfo {
    std::string devnode;
    std::string usb_parent;
    std::string hid_name;
    uint16_t vid = 0;
    uint16_t pid = 0;
    bool is_gamepad = false;
    bool is_bragi = false;
};

std::optional<HidrawInfo> inspect_hidraw(const fs::path& sys_entry) {
    HidrawInfo info;
    info.devnode = "/dev/" + sys_entry.filename().string();

    std::ifstream uevent(sys_entry / "device" / "uevent");
    if (!uevent) return std::nullopt;
    std::string line;
    bool got_id = false;
    while (std::getline(uevent, line)) {
        if (line.rfind("HID_ID=", 0) == 0) {
            // Format: BUS:VID:PID (hex)
            auto val = line.substr(7);
            auto c1 = val.find(':');
            auto c2 = val.find(':', c1 == std::string::npos ? 0 : c1 + 1);
            if (c1 != std::string::npos && c2 != std::string::npos) {
                try {
                    info.vid = static_cast<uint16_t>(std::stoul(val.substr(c1 + 1, c2 - c1 - 1), nullptr, 16));
                    info.pid = static_cast<uint16_t>(std::stoul(val.substr(c2 + 1), nullptr, 16));
                    got_id = true;
                } catch (...) {
                    return std::nullopt;
                }
            }
        } else if (line.rfind("HID_NAME=", 0) == 0) {
            info.hid_name = line.substr(9);
        }
    }
    if (!got_id || info.vid != kCorsairVid) return std::nullopt;
    if (info.pid != kPidWired && info.pid != kPidWirelessActive && info.pid != kPidWirelessIdle) {
        return std::nullopt;
    }

    std::error_code ec;
    fs::path dev_real = fs::canonical(sys_entry / "device", ec);
    if (ec) return std::nullopt;
    // .../usb3/3-2/3-2.2/3-2.2:1.3/0003:1B1C:3A08.0020 -> parent USB device is 2 levels up
    info.usb_parent = dev_real.parent_path().parent_path().string();

    std::vector<uint8_t> desc;
    if (read_file_bytes(sys_entry / "device" / "report_descriptor", desc)) {
        // Usage Page (Generic Desktop 0x01), Usage (Game Pad 0x05)
        info.is_gamepad = contains_bytes(desc, {0x05, 0x01, 0x09, 0x05});
        // Usage Page (Corsair Bragi 0xFF42)
        info.is_bragi = contains_bytes(desc, {0x06, 0x42, 0xff});
    }
    return info;
}

}  // namespace

DiscoverySnapshot discover_scuf_v2() {
    DiscoverySnapshot snap;
    std::error_code ec;
    if (!fs::exists("/sys/class/hidraw", ec)) return snap;

    std::unordered_map<std::string, DiscoveredController> by_parent;

    for (const auto& entry : fs::directory_iterator("/sys/class/hidraw", ec)) {
        auto info = inspect_hidraw(entry.path());
        if (!info) continue;
        if (info->pid == kPidWirelessIdle) {
            snap.dongle_idle_present = true;
            continue;
        }
        auto& ctrl = by_parent[info->usb_parent];
        ctrl.vid = info->vid;
        ctrl.pid = info->pid;
        ctrl.usb_parent = info->usb_parent;
        ctrl.product_name = info->hid_name;
        ctrl.transport = (info->pid == kPidWired) ? TransportKind::Wired : TransportKind::Wireless;
        if (info->is_gamepad) ctrl.gamepad_hidraw = info->devnode;
        if (info->is_bragi) ctrl.bragi_hidraw = info->devnode;
    }

    std::optional<DiscoveredController> wired;
    std::optional<DiscoveredController> wireless;
    for (auto& [_, ctrl] : by_parent) {
        if (ctrl.gamepad_hidraw.empty()) continue;
        if (ctrl.transport == TransportKind::Wired) wired = ctrl;
        else if (ctrl.transport == TransportKind::Wireless) wireless = ctrl;
    }

    // Prefer wired when the user explicitly flips the physical switch to USB-C Wired
    if (wired) snap.active = wired;
    else if (wireless) snap.active = wireless;

    return snap;
}

std::optional<int> find_scuf_alsa_card() {
    std::error_code ec;
    if (!fs::exists("/proc/asound", ec)) return std::nullopt;
    for (int card = 0; card < 32; ++card) {
        fs::path usbid = fs::path("/proc/asound") / ("card" + std::to_string(card)) / "usbid";
        std::ifstream in(usbid);
        if (!in) continue;
        std::string id;
        std::getline(in, id);
        if (id.rfind("1b1c:3a08", 0) == 0 || id.rfind("1b1c:3a05", 0) == 0) {
            return card;
        }
    }
    return std::nullopt;
}

}  // namespace grip
