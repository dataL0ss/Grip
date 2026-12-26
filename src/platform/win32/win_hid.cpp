#include "platform/win32/win_hid.hpp"

#ifdef _WIN32

#include <algorithm>
#include <cstring>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <setupapi.h>

namespace grip {
namespace {

std::string wide_to_utf8(const wchar_t* text) {
    if (!text || !*text) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), bytes, nullptr, nullptr);
    if (!out.empty() && out.back() == '\0') out.pop_back();
    return out;
}

std::wstring utf8_to_wide(const std::string& text) {
    if (text.empty()) return {};
    const int chars = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (chars <= 0) return {};
    std::wstring out(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), chars);
    if (!out.empty() && out.back() == L'\0') out.pop_back();
    return out;
}

std::string parent_instance_id(DEVINST inst) {
    DEVINST parent = 0;
    if (CM_Get_Parent(&parent, inst, 0) != CR_SUCCESS) return {};
    wchar_t id[MAX_DEVICE_ID_LEN] = {};
    if (CM_Get_Device_IDW(parent, id, MAX_DEVICE_ID_LEN, 0) != CR_SUCCESS) return {};
    return wide_to_utf8(id);
}

bool wanted_pid(uint16_t pid) {
    return pid == kPidWired || pid == kPidWirelessActive || pid == kPidWirelessIdle;
}

DWORD CALLBACK hotplug_cb(HCMNOTIFICATION, PVOID context, CM_NOTIFY_ACTION, PCM_NOTIFY_EVENT_DATA, DWORD) {
    auto* fn = static_cast<std::function<void()>*>(context);
    if (fn && *fn) (*fn)();
    return ERROR_SUCCESS;
}

}  // namespace

WinDiscovery discover_win_controllers() {
    WinDiscovery snap;
    GUID hid_guid{};
    HidD_GetHidGuid(&hid_guid);
    HDEVINFO info = SetupDiGetClassDevsW(&hid_guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE) return snap;

    std::vector<WinHidCollection> cols;
    SP_DEVICE_INTERFACE_DATA iface{};
    iface.cbSize = sizeof(iface);
    for (DWORD index = 0; SetupDiEnumDeviceInterfaces(info, nullptr, &hid_guid, index, &iface); ++index) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &iface, nullptr, 0, &need, nullptr);
        if (need < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<uint8_t> buf(need);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof(dev);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &iface, detail, need, nullptr, &dev)) continue;

        HANDLE handle = CreateFileW(detail->DevicePath, GENERIC_READ | GENERIC_WRITE,
                                    FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                    FILE_FLAG_OVERLAPPED, nullptr);
        if (handle == INVALID_HANDLE_VALUE) continue;
        HIDD_ATTRIBUTES attr{};
        attr.Size = sizeof(attr);
        bool keep = HidD_GetAttributes(handle, &attr) && attr.VendorID == kCorsairVid && wanted_pid(attr.ProductID);
        WinHidCollection col;
        if (keep) {
            PHIDP_PREPARSED_DATA preparsed = nullptr;
            if (HidD_GetPreparsedData(handle, &preparsed)) {
                HIDP_CAPS caps{};
                if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
                    col.usage_page = caps.UsagePage;
                    col.usage = caps.Usage;
                }
                HidD_FreePreparsedData(preparsed);
            }
            col.path_utf8 = wide_to_utf8(detail->DevicePath);
            wchar_t instance[MAX_DEVICE_ID_LEN] = {};
            if (SetupDiGetDeviceInstanceIdW(info, &dev, instance, MAX_DEVICE_ID_LEN, nullptr)) {
                col.instance_id = wide_to_utf8(instance);
            }
            col.parent_id = parent_instance_id(dev.DevInst);
            col.vid = attr.VendorID;
            col.pid = attr.ProductID;
        }
        CloseHandle(handle);
        if (keep && !col.path_utf8.empty()) cols.push_back(std::move(col));
    }
    SetupDiDestroyDeviceInfoList(info);

    for (const auto& col : cols) {
        if (col.pid == kPidWirelessIdle) snap.dongle_idle_present = true;
    }

    auto better = [](uint16_t pid) {
        if (pid == kPidWired) return 2;
        if (pid == kPidWirelessActive) return 1;
        return 0;
    };
    std::string best_parent;
    int best_rank = 0;
    for (const auto& col : cols) {
        const int rank = better(col.pid);
        if (rank > best_rank) {
            best_rank = rank;
            best_parent = col.parent_id;
        }
    }
    if (best_rank == 0) return snap;

    WinControllerPaths dev;
    for (const auto& col : cols) {
        if (col.parent_id != best_parent || better(col.pid) != best_rank) continue;
        dev.vid = col.vid;
        dev.pid = col.pid;
        dev.transport = (col.pid == kPidWired) ? TransportKind::Wired : TransportKind::Wireless;
        const bool gamepad = col.usage_page == 0x0001 && col.usage == 0x0005;
        const bool bragi = col.usage_page == 0xFF42 && col.usage == 0x0001;
        const bool consumer = col.usage_page == 0x000C && col.usage == 0x0001;
        if (gamepad) {
            dev.gamepad_path = col.path_utf8;
            dev.gamepad_instance_id = col.instance_id;
        } else if (bragi) {
            dev.bragi_path = col.path_utf8;
        } else if (consumer && dev.consumer_path.empty()) {
            dev.consumer_path = col.path_utf8;
        }
    }
    if (!dev.gamepad_path.empty() || !dev.bragi_path.empty()) snap.active = std::move(dev);
    return snap;
}

WinHotplug::WinHotplug(std::function<void()> on_change) : on_change_(std::move(on_change)) {
    CM_NOTIFY_FILTER filter{};
    filter.cbSize = sizeof(filter);
    filter.FilterType = CM_NOTIFY_FILTER_TYPE_DEVICEINTERFACE;
    HidD_GetHidGuid(&filter.u.DeviceInterface.ClassGuid);
    HCMNOTIFICATION handle = nullptr;
    if (CM_Register_Notification(&filter, &on_change_, hotplug_cb, &handle) == CR_SUCCESS) {
        notify_ = handle;
    }
}

WinHotplug::~WinHotplug() {
    if (notify_) CM_Unregister_Notification(static_cast<HCMNOTIFICATION>(notify_));
}

WinHidDevice::~WinHidDevice() { close(); }

bool WinHidDevice::open(const std::string& path_utf8) {
    close();
    const std::wstring path = utf8_to_wide(path_utf8);
    if (path.empty()) return false;
    HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!event) {
        CloseHandle(handle);
        return false;
    }
    PHIDP_PREPARSED_DATA preparsed = nullptr;
    if (HidD_GetPreparsedData(handle, &preparsed)) {
        HIDP_CAPS caps{};
        if (HidP_GetCaps(preparsed, &caps) == HIDP_STATUS_SUCCESS) {
            if (caps.InputReportByteLength > 0) input_len_ = caps.InputReportByteLength;
            if (caps.OutputReportByteLength > 0) output_len_ = caps.OutputReportByteLength;
        }
        HidD_FreePreparsedData(preparsed);
    }
    handle_ = handle;
    event_ = event;
    return true;
}

void WinHidDevice::close() {
    if (handle_) {
        CancelIoEx(static_cast<HANDLE>(handle_), nullptr);
        CloseHandle(static_cast<HANDLE>(handle_));
        handle_ = nullptr;
    }
    if (event_) {
        CloseHandle(static_cast<HANDLE>(event_));
        event_ = nullptr;
    }
    input_len_ = 64;
    output_len_ = 64;
}

bool WinHidDevice::write_report(const uint8_t* data, size_t n) {
    if (!handle_ || !data || n == 0) return false;
    std::vector<uint8_t> padded(std::max<size_t>(n, output_len_), 0);
    std::memcpy(padded.data(), data, n);
    OVERLAPPED ov{};
    ov.hEvent = event_;
    ResetEvent(static_cast<HANDLE>(event_));
    DWORD wrote = 0;
    if (!WriteFile(static_cast<HANDLE>(handle_), padded.data(), static_cast<DWORD>(padded.size()), &wrote, &ov)) {
        if (GetLastError() != ERROR_IO_PENDING) return false;
        if (WaitForSingleObject(static_cast<HANDLE>(event_), 250) != WAIT_OBJECT_0) {
            CancelIoEx(static_cast<HANDLE>(handle_), &ov);
            WaitForSingleObject(static_cast<HANDLE>(event_), INFINITE);
            return false;
        }
        if (!GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &wrote, FALSE)) return false;
    }
    return wrote == padded.size();
}

int WinHidDevice::read_report(uint8_t* buf, size_t cap, int timeout_ms) {
    if (!handle_ || !buf || cap == 0) return -1;
    OVERLAPPED ov{};
    ov.hEvent = event_;
    ResetEvent(static_cast<HANDLE>(event_));
    const DWORD to_read = static_cast<DWORD>(std::min<size_t>(cap, input_len_ == 0 ? cap : input_len_));
    DWORD got = 0;
    if (!ReadFile(static_cast<HANDLE>(handle_), buf, to_read, &got, &ov)) {
        if (GetLastError() != ERROR_IO_PENDING) return -1;
        const DWORD wait_ms = timeout_ms < 0 ? INFINITE : static_cast<DWORD>(timeout_ms);
        if (WaitForSingleObject(static_cast<HANDLE>(event_), wait_ms) != WAIT_OBJECT_0) {
            CancelIoEx(static_cast<HANDLE>(handle_), &ov);
            WaitForSingleObject(static_cast<HANDLE>(event_), INFINITE);
            return 0;
        }
        if (!GetOverlappedResult(static_cast<HANDLE>(handle_), &ov, &got, FALSE)) return -1;
    }
    return got == 0 ? -1 : static_cast<int>(got);
}

}  // namespace grip

#endif
