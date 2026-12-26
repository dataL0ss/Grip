#include "platform/win32/win_window_watcher.hpp"

#ifdef _WIN32

#include <future>
#include <string>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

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

std::string foreground_exe(HWND hwnd) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return {};
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return {};
    wchar_t path[MAX_PATH] = {};
    DWORD size = MAX_PATH;
    const BOOL ok = QueryFullProcessImageNameW(process, 0, path, &size);
    CloseHandle(process);
    if (!ok) return {};
    std::wstring wide(path, size);
    const auto slash = wide.find_last_of(L"\\/");
    if (slash != std::wstring::npos) wide.erase(0, slash + 1);
    return wide_to_utf8(wide.c_str());
}

std::string foreground_title(HWND hwnd) {
    wchar_t title[512] = {};
    GetWindowTextW(hwnd, title, 512);
    return wide_to_utf8(title);
}

struct WatchState {
    std::function<void(std::string, std::string)> on_foreground;
    DWORD thread_id = 0;
    HWINEVENTHOOK hook = nullptr;
    std::thread thread;
};

WatchState* g_watch = nullptr;

void CALLBACK on_foreground_event(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    if (!g_watch || !hwnd || !g_watch->on_foreground) return;
    g_watch->on_foreground(foreground_exe(hwnd), foreground_title(hwnd));
}

}  // namespace

struct WinWindowWatcher::Impl {
    WatchState state;
};

WinWindowWatcher::WinWindowWatcher(std::function<void(std::string, std::string)> on_foreground)
    : impl_(new Impl) {
    impl_->state.on_foreground = std::move(on_foreground);
    std::promise<DWORD> ready;
    auto ready_id = ready.get_future();
    impl_->state.thread = std::thread([this, ready = std::move(ready)]() mutable {
        MSG bootstrap{};
        PeekMessageW(&bootstrap, nullptr, WM_USER, WM_USER, PM_NOREMOVE);
        impl_->state.thread_id = GetCurrentThreadId();
        g_watch = &impl_->state;
        impl_->state.hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                             on_foreground_event, 0, 0,
                                             WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
        ready.set_value(impl_->state.thread_id);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (impl_->state.hook) {
            UnhookWinEvent(impl_->state.hook);
            impl_->state.hook = nullptr;
        }
        g_watch = nullptr;
    });
    impl_->state.thread_id = ready_id.get();
}

WinWindowWatcher::~WinWindowWatcher() {
    if (!impl_) return;
    if (impl_->state.thread_id != 0) {
        PostThreadMessageW(impl_->state.thread_id, WM_QUIT, 0, 0);
    }
    if (impl_->state.thread.joinable()) impl_->state.thread.join();
    delete impl_;
    impl_ = nullptr;
}

}  // namespace grip

#endif
