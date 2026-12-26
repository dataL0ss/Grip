#pragma once

#ifdef _WIN32

#include <functional>
#include <string>

namespace grip {

inline constexpr wchar_t kGripPipeName[] = L"\\\\.\\pipe\\Grip";

// Owner-only named pipe. One JSON object per line.
// Subscribe is handled here. Every other line is handed to the engine.
class WinPipeServer {
public:
    using Handler = std::function<std::string(const std::string& line)>;

    explicit WinPipeServer(Handler handler);
    ~WinPipeServer();

    WinPipeServer(const WinPipeServer&) = delete;
    WinPipeServer& operator=(const WinPipeServer&) = delete;

    void start();
    void stop();

    // Queues an event line for connections that sent Subscribe. Does not block on a client.
    void publish(const std::string& line);

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

// Short-lived client used by gripctl. Returns the response line, or empty on failure.
std::string win_pipe_transact(const std::string& request_line);

}  // namespace grip

#endif
