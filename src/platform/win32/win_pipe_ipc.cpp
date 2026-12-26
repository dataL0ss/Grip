#include "platform/win32/win_pipe_ipc.hpp"

#ifdef _WIN32

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sddl.h>

namespace grip {
namespace {

using json = nlohmann::json;

struct Conn {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    HANDLE wake = nullptr;
    std::mutex mu;
    std::deque<std::string> outbox;
    bool subscribed = false;
    bool alive = true;
};

bool write_line(HANDLE pipe, const std::string& line) {
    std::string out = line;
    if (out.empty() || out.back() != '\n') out.push_back('\n');
    OVERLAPPED ov{};
    ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ov.hEvent) return false;
    DWORD wrote = 0;
    BOOL ok = WriteFile(pipe, out.data(), static_cast<DWORD>(out.size()), &wrote, &ov);
    if (!ok && GetLastError() == ERROR_IO_PENDING) {
        if (WaitForSingleObject(ov.hEvent, 1000) == WAIT_OBJECT_0) {
            ok = GetOverlappedResult(pipe, &ov, &wrote, FALSE);
        } else {
            CancelIoEx(pipe, &ov);
            WaitForSingleObject(ov.hEvent, INFINITE);
            ok = FALSE;
        }
    }
    CloseHandle(ov.hEvent);
    return ok == TRUE && wrote == out.size();
}

}  // namespace

struct WinPipeServer::Impl {
    Handler handler;
    std::mutex list_mu;
    std::vector<std::shared_ptr<Conn>> conns;
    std::vector<std::thread> servers;
    std::thread accept;
    HANDLE stop_event = nullptr;
    std::atomic<bool> stop{false};

    void serve(std::shared_ptr<Conn> conn) {
        std::string pending;
        OVERLAPPED read_ov{};
        read_ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        char tmp[4096];
        if (!read_ov.hEvent) {
            CancelIoEx(conn->pipe, nullptr);
            DisconnectNamedPipe(conn->pipe);
            CloseHandle(conn->pipe);
            conn->pipe = INVALID_HANDLE_VALUE;
            if (conn->wake) {
                CloseHandle(conn->wake);
                conn->wake = nullptr;
            }
            return;
        }

        auto pump_lines = [&] {
            size_t pos = 0;
            while ((pos = pending.find('\n')) != std::string::npos) {
                std::string line = pending.substr(0, pos);
                pending.erase(0, pos + 1);
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.empty()) continue;
                std::string response;
                try {
                    auto req = json::parse(line);
                    if (req.value("method", "") == "Subscribe") {
                        {
                            std::lock_guard<std::mutex> lock(conn->mu);
                            conn->subscribed = true;
                        }
                        json resp = {{"id", req.contains("id") ? req["id"] : json()}, {"ok", true}, {"result", true}};
                        response = resp.dump();
                    } else if (handler) {
                        response = handler(line);
                    }
                } catch (...) {
                    response = "{\"id\":null,\"ok\":false,\"error\":\"bad json\"}";
                }
                if (!response.empty() && !write_line(conn->pipe, response)) return false;
            }
            return true;
        };

        // 1 = bytes appended, 0 = read pending, -1 = dead pipe.
        auto start_read = [&]() -> int {
            ResetEvent(read_ov.hEvent);
            DWORD got = 0;
            if (ReadFile(conn->pipe, tmp, sizeof(tmp), &got, &read_ov)) {
                if (got == 0) return -1;
                pending.append(tmp, got);
                return 1;
            }
            if (GetLastError() == ERROR_IO_PENDING) return 0;
            return -1;
        };

        bool read_pending = false;
        while (!stop.load()) {
            if (!read_pending) {
                const int started = start_read();
                if (started < 0) break;
                if (started > 0) {
                    if (!pump_lines()) break;
                    continue;
                }
                read_pending = true;
            }

            HANDLE waits[2] = {read_ov.hEvent, conn->wake};
            const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (stop.load()) break;
            if (w == WAIT_OBJECT_0) {
                DWORD got = 0;
                if (!GetOverlappedResult(conn->pipe, &read_ov, &got, FALSE) || got == 0) break;
                pending.append(tmp, got);
                read_pending = false;
                if (!pump_lines()) break;
            } else if (w == WAIT_OBJECT_0 + 1) {
                std::deque<std::string> local;
                {
                    std::lock_guard<std::mutex> lock(conn->mu);
                    std::swap(local, conn->outbox);
                }
                bool failed = false;
                for (const auto& line : local) {
                    if (!write_line(conn->pipe, line)) {
                        failed = true;
                        break;
                    }
                }
                if (failed) break;
            } else {
                break;
            }
        }

        CloseHandle(read_ov.hEvent);
        {
            std::lock_guard<std::mutex> lock(conn->mu);
            conn->alive = false;
            conn->subscribed = false;
        }
        CancelIoEx(conn->pipe, nullptr);
        DisconnectNamedPipe(conn->pipe);
        CloseHandle(conn->pipe);
        conn->pipe = INVALID_HANDLE_VALUE;
        if (conn->wake) {
            CloseHandle(conn->wake);
            conn->wake = nullptr;
        }
        {
            std::lock_guard<std::mutex> lock(list_mu);
            conns.erase(std::remove(conns.begin(), conns.end(), conn), conns.end());
        }
    }
};

WinPipeServer::WinPipeServer(Handler handler) : impl_(new Impl) {
    impl_->handler = std::move(handler);
}

WinPipeServer::~WinPipeServer() {
    stop();
    delete impl_;
    impl_ = nullptr;
}

void WinPipeServer::start() {
    if (!impl_ || impl_->accept.joinable()) return;
    impl_->stop.store(false);
    impl_->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    impl_->accept = std::thread([this] {
        while (!impl_->stop.load()) {
            PSECURITY_DESCRIPTOR sd = nullptr;
            ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;OW)", SDDL_REVISION_1, &sd,
                                                                 nullptr);
            SECURITY_ATTRIBUTES sa{};
            sa.nLength = sizeof(sa);
            sa.lpSecurityDescriptor = sd;
            sa.bInheritHandle = FALSE;
            HANDLE pipe = CreateNamedPipeW(kGripPipeName, PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                                           PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                           PIPE_UNLIMITED_INSTANCES, 64 * 1024, 64 * 1024, 0, sd ? &sa : nullptr);
            if (sd) LocalFree(sd);
            if (pipe == INVALID_HANDLE_VALUE) {
                if (impl_->stop.load()) break;
                Sleep(200);
                continue;
            }
            OVERLAPPED ov{};
            ov.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            if (!ov.hEvent) {
                CloseHandle(pipe);
                break;
            }
            const BOOL connected = ConnectNamedPipe(pipe, &ov);
            if (!connected && GetLastError() != ERROR_IO_PENDING && GetLastError() != ERROR_PIPE_CONNECTED) {
                CloseHandle(ov.hEvent);
                CloseHandle(pipe);
                continue;
            }
            if (!connected && GetLastError() == ERROR_IO_PENDING) {
                HANDLE waits[2] = {ov.hEvent, impl_->stop_event};
                const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
                if (w != WAIT_OBJECT_0) {
                    CancelIoEx(pipe, &ov);
                    WaitForSingleObject(ov.hEvent, INFINITE);
                    CloseHandle(ov.hEvent);
                    CloseHandle(pipe);
                    break;
                }
                DWORD unused = 0;
                GetOverlappedResult(pipe, &ov, &unused, FALSE);
            }
            CloseHandle(ov.hEvent);
            if (impl_->stop.load()) {
                CloseHandle(pipe);
                break;
            }
            auto conn = std::make_shared<Conn>();
            conn->pipe = pipe;
            conn->wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
            {
                std::lock_guard<std::mutex> lock(impl_->list_mu);
                impl_->conns.push_back(conn);
            }
            impl_->servers.emplace_back([this, conn] { impl_->serve(conn); });
        }
    });
}

void WinPipeServer::stop() {
    if (!impl_) return;
    impl_->stop.store(true);
    if (impl_->stop_event) SetEvent(impl_->stop_event);
    if (impl_->accept.joinable()) impl_->accept.join();
    std::vector<std::shared_ptr<Conn>> copy;
    {
        std::lock_guard<std::mutex> lock(impl_->list_mu);
        copy = impl_->conns;
    }
    for (auto& conn : copy) {
        if (conn->wake) SetEvent(conn->wake);
        if (conn->pipe != INVALID_HANDLE_VALUE) CancelIoEx(conn->pipe, nullptr);
    }
    for (auto& thread : impl_->servers) {
        if (thread.joinable()) thread.join();
    }
    impl_->servers.clear();
    if (impl_->stop_event) {
        CloseHandle(impl_->stop_event);
        impl_->stop_event = nullptr;
    }
}

void WinPipeServer::publish(const std::string& line) {
    if (!impl_) return;
    std::vector<std::shared_ptr<Conn>> copy;
    {
        std::lock_guard<std::mutex> lock(impl_->list_mu);
        for (const auto& conn : impl_->conns) {
            if (conn->subscribed) copy.push_back(conn);
        }
    }
    for (auto& conn : copy) {
        std::lock_guard<std::mutex> lock(conn->mu);
        if (!conn->alive || !conn->subscribed) continue;
        conn->outbox.push_back(line);
        if (conn->wake) SetEvent(conn->wake);
    }
}

std::string win_pipe_transact(const std::string& request_line) {
    HANDLE pipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 50 && pipe == INVALID_HANDLE_VALUE; ++attempt) {
        pipe = CreateFileW(kGripPipeName, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) Sleep(100);
    }
    if (pipe == INVALID_HANDLE_VALUE) return {};

    std::string out = request_line;
    if (out.empty() || out.back() != '\n') out.push_back('\n');
    DWORD wrote = 0;
    if (!WriteFile(pipe, out.data(), static_cast<DWORD>(out.size()), &wrote, nullptr)) {
        CloseHandle(pipe);
        return {};
    }

    std::string buf;
    const auto deadline = GetTickCount64() + 3000;
    while (buf.find('\n') == std::string::npos && GetTickCount64() < deadline) {
        DWORD avail = 0;
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &avail, nullptr)) break;
        if (avail == 0) {
            Sleep(10);
            continue;
        }
        char tmp[1024];
        DWORD chunk = std::min<DWORD>(avail, sizeof(tmp));
        DWORD got = 0;
        if (!ReadFile(pipe, tmp, chunk, &got, nullptr)) break;
        buf.append(tmp, got);
    }
    CloseHandle(pipe);
    const auto pos = buf.find('\n');
    if (pos == std::string::npos) return {};
    if (pos > 0 && buf[pos - 1] == '\r') return buf.substr(0, pos - 1);
    return buf.substr(0, pos);
}

}  // namespace grip

#endif
