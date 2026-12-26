#pragma once

#include "common/profile.hpp"
#include "common/types.hpp"
#include "daemon/ipc_types.hpp"

#include <sdbus-c++/sdbus-c++.h>

#include <memory>
#include <mutex>
#include <string>

namespace grip {

inline constexpr const char* kDbusServiceName = "org.omarchy.Grip";
inline constexpr const char* kDbusObjectPath = "/org/omarchy/Grip";
inline constexpr const char* kDbusInterfaceName = "org.omarchy.Grip.Manager";

class DbusServer {
public:
    DbusServer() = default;
    ~DbusServer();

    bool start(DaemonCallbacks callbacks, const std::string& custom_bus_address = {});
    void stop();
    bool is_running() const { return conn_ != nullptr; }

    void emit_state_changed(const std::string& status_json);
    void emit_live_frame(const std::string& frame_json);

private:
    std::unique_ptr<sdbus::IConnection> conn_;
    std::unique_ptr<sdbus::IObject> object_;
    DaemonCallbacks cb_;
    std::mutex emit_mu_;
};

}  // namespace grip
