#include <fcntl.h>
#include <hidapi/hidapi.h>
#include <libudev.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr uint16_t kCorsairVid = 0x1b1c;
constexpr std::array<uint16_t, 3> kScufV2Pids = {0x3a05, 0x3a08, 0x3a09};

bool is_scuf_v2(uint16_t vid, uint16_t pid) {
    if (vid != kCorsairVid) return false;
    for (auto p : kScufV2Pids) {
        if (p == pid) return true;
    }
    return false;
}

std::string hex_bytes(const uint8_t* data, size_t len) {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0');
    for (size_t i = 0; i < len; ++i) {
        if (i > 0) oss << ' ';
        oss << std::setw(2) << static_cast<unsigned>(data[i]);
    }
    return oss.str();
}

std::string wstring_to_utf8(const wchar_t* ws) {
    if (!ws) return "(null)";
    std::string out;
    for (; *ws; ++ws) {
        if (*ws < 0x80) {
            out.push_back(static_cast<char>(*ws));
        } else {
            out.push_back('?');
        }
    }
    return out;
}

void dump_report_descriptor(const std::string& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        std::cout << "    [open failed: " << std::strerror(errno) << "]\n";
        return;
    }
    int desc_size = 0;
    if (::ioctl(fd, HIDIOCGRDESCSIZE, &desc_size) < 0) {
        std::cout << "    [HIDIOCGRDESCSIZE failed: " << std::strerror(errno) << "]\n";
        ::close(fd);
        return;
    }
    hidraw_report_descriptor rpt_desc{};
    rpt_desc.size = static_cast<uint32_t>(desc_size);
    if (::ioctl(fd, HIDIOCGRDESC, &rpt_desc) < 0) {
        std::cout << "    [HIDIOCGRDESC failed: " << std::strerror(errno) << "]\n";
        ::close(fd);
        return;
    }
    std::cout << "    Report Descriptor (" << desc_size << " bytes):\n";
    for (int i = 0; i < desc_size; i += 16) {
        int chunk = std::min(16, desc_size - i);
        std::cout << "      " << std::setw(4) << std::setfill('0') << std::hex << i << ": "
                  << hex_bytes(rpt_desc.value + i, static_cast<size_t>(chunk)) << std::dec << "\n";
    }
    ::close(fd);
}

void list_devices(bool dump_desc) {
    std::cout << "=== Grip Read-Only HID Device Enumeration ===\n";
    hid_device_info* devs = hid_enumerate(kCorsairVid, 0x0000);
    int found = 0;
    for (auto* cur = devs; cur != nullptr; cur = cur->next) {
        if (!is_scuf_v2(cur->vendor_id, cur->product_id)) continue;
        ++found;
        std::cout << "\n[" << found << "] " << (cur->path ? cur->path : "(no path)") << "\n"
                  << "    VID:PID      = " << std::hex << std::setfill('0') << std::setw(4)
                  << cur->vendor_id << ":" << std::setw(4) << cur->product_id << std::dec << "\n"
                  << "    Product      = " << wstring_to_utf8(cur->product_string) << "\n"
                  << "    Manufacturer = " << wstring_to_utf8(cur->manufacturer_string) << "\n"
                  << "    Serial       = " << wstring_to_utf8(cur->serial_number) << "\n"
                  << "    Interface    = " << cur->interface_number << "\n"
                  << "    UsagePage:Us = 0x" << std::hex << cur->usage_page << ":0x" << cur->usage
                  << std::dec << "\n"
                  << "    Release      = 0x" << std::hex << cur->release_number << std::dec << "\n";
        if (dump_desc && cur->path) {
            dump_report_descriptor(cur->path);
        }
    }
    hid_free_enumeration(devs);
    if (found == 0) {
        std::cout << "No SCUF Envision Pro V2 (1b1c:3a05 / 3a08 / 3a09) hidraw nodes found.\n";
    }
}

bool bragi_get_property(int fd, uint8_t target, uint8_t prop_id, std::array<uint8_t, 64>& resp,
                        int timeout_ms = 250) {
    // Drain stale input first
    uint8_t drain[64];
    while (::read(fd, drain, sizeof(drain)) > 0) {}

    // Interface 4 Bragi Output Report ID is 0x02 (total 64 bytes: 1 byte report ID + 63 bytes payload).
    // Byte 0: Report ID (0x02)
    // Byte 1: Target ID (0x08 = host/dongle, 0x09 = wireless child 1)
    // Byte 2: Command (0x02 = GET_PROPERTY)
    // Byte 3..4: Property ID (uint16 LE)
    std::array<uint8_t, 64> req{};
    req[0] = 0x02;
    req[1] = target;
    req[2] = 0x02;
    req[3] = prop_id;
    req[4] = 0x00;
    ssize_t w = ::write(fd, req.data(), req.size());
    if (w < 0) {
        std::cout << "  write failed (target=0x" << std::hex << unsigned(target) << ", prop=0x"
                  << unsigned(prop_id) << std::dec << "): " << std::strerror(errno) << "\n";
        return false;
    }

    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < deadline) {
        auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(
                       deadline - std::chrono::steady_clock::now())
                       .count();
        if (rem <= 0) break;
        pollfd pfd{fd, POLLIN, 0};
        int rc = ::poll(&pfd, 1, static_cast<int>(rem));
        if (rc <= 0) break;
        resp.fill(0);
        ssize_t r = ::read(fd, resp.data(), resp.size());
        if (r > 0 && resp[0] == 0x01) {
            return true;
        }
    }
    return false;
}

void probe_bragi(const std::string& path, uint8_t target) {
    std::cout << "\n=== Read-Only Bragi Probe on " << path << " (target=0x" << std::hex
              << unsigned(target) << std::dec << ") ===\n";
    int fd = ::open(path.c_str(), O_RDWR | O_NONBLOCK);
    if (fd < 0) {
        std::cerr << "open(" << path << ") failed: " << std::strerror(errno) << "\n";
        return;
    }

    struct PropDesc {
        uint8_t id;
        const char* name;
    };
    constexpr std::array<PropDesc, 12> kProps = {{
        {0x01, "PollingRate"},
        {0x02, "Brightness/Prop02"},
        {0x03, "OperatingMode(HW/SW)"},
        {0x04, "Prop04"},
        {0x0f, "BatteryLevel"},
        {0x10, "BatteryStatus"},
        {0x11, "VendorId"},
        {0x12, "ProductId"},
        {0x13, "FirmwareVersion"},
        {0x14, "BootloaderVersion"},
        {0x15, "WirelessVersion"},
        {0x36, "SubdeviceBitmap"},
    }};

    for (const auto& prop : kProps) {
        std::array<uint8_t, 64> resp{};
        if (bragi_get_property(fd, target, prop.id, resp)) {
            std::cout << "  prop 0x" << std::hex << std::setw(2) << std::setfill('0')
                      << unsigned(prop.id) << std::dec << " (" << std::left << std::setw(20)
                      << std::setfill(' ') << prop.name << "): " << hex_bytes(resp.data(), 16)
                      << "\n";
        } else {
            std::cout << "  prop 0x" << std::hex << std::setw(2) << std::setfill('0')
                      << unsigned(prop.id) << std::dec << " (" << std::left << std::setw(20)
                      << std::setfill(' ') << prop.name << "): <timeout>\n";
        }
    }
    ::close(fd);
}

void watch_reports(const std::string& path, int seconds) {
    std::cout << "\n=== Watching Raw HID Reports on " << path << " for " << seconds
              << "s ===\n";
    int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
        std::cerr << "open(" << path << ") failed: " << std::strerror(errno) << "\n";
        return;
    }

    std::vector<uint8_t> last;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    uint64_t count = 0;

    while (std::chrono::steady_clock::now() < deadline) {
        pollfd pfd{fd, POLLIN, 0};
        int rc = ::poll(&pfd, 1, 100);
        if (rc <= 0) continue;
        std::array<uint8_t, 64> buf{};
        ssize_t n = ::read(fd, buf.data(), buf.size());
        if (n <= 0) continue;
        ++count;
        std::vector<uint8_t> cur(buf.begin(), buf.begin() + n);
        if (cur != last) {
            std::cout << "[#" << std::setw(4) << count << " len=" << n << "] "
                      << hex_bytes(cur.data(), cur.size());
            if (!last.empty() && last.size() == cur.size()) {
                std::cout << "  DIFF:";
                for (size_t i = 0; i < cur.size(); ++i) {
                    if (cur[i] != last[i]) {
                        std::cout << " [" << i << ":" << std::hex << std::setw(2)
                                  << std::setfill('0') << unsigned(last[i]) << "->" << std::setw(2)
                                  << unsigned(cur[i]) << std::dec << "]";
                    }
                }
            }
            std::cout << "\n" << std::flush;
            last = std::move(cur);
        }
    }
    std::cout << "Total packets received: " << count << "\n";
    ::close(fd);
}

}  // namespace

int main(int argc, char** argv) {
    if (hid_init() != 0) {
        std::cerr << "hid_init failed\n";
        return 1;
    }

    if (argc >= 2 && std::string(argv[1]) == "--desc") {
        list_devices(true);
    } else if (argc >= 3 && std::string(argv[1]) == "--bragi") {
        uint8_t target = 0x08;
        if (argc >= 4) target = static_cast<uint8_t>(std::stoul(argv[3], nullptr, 0));
        probe_bragi(argv[2], target);
    } else if (argc >= 3 && std::string(argv[1]) == "--watch") {
        int secs = (argc >= 4) ? std::stoi(argv[3]) : 10;
        watch_reports(argv[2], secs);
    } else {
        list_devices(false);
        std::cout << "\nUsage:\n"
                  << "  grip-probe                      List SCUF V2 hidraw nodes\n"
                  << "  grip-probe --desc               List nodes + full HID report descriptors\n"
                  << "  grip-probe --bragi /dev/hidrawX [0x08|0x09]  Read-only Bragi property dump\n"
                  << "  grip-probe --watch /dev/hidrawX [secs]       Live packet & byte-diff watcher\n";
    }

    hid_exit();
    return 0;
}
