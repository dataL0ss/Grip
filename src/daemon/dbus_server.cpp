#include "daemon/dbus_server.hpp"

namespace grip {

DbusServer::~DbusServer() {
    stop();
}

bool DbusServer::start(DaemonCallbacks callbacks, const std::string& custom_bus_address) {
    stop();
    cb_ = std::move(callbacks);
    try {
        if (!custom_bus_address.empty()) {
            conn_ = sdbus::createSessionBusConnectionWithAddress(custom_bus_address);
            conn_->requestName(sdbus::ServiceName{kDbusServiceName});
        } else {
            conn_ = sdbus::createSessionBusConnection(sdbus::ServiceName{kDbusServiceName});
        }
        object_ = sdbus::createObject(*conn_, sdbus::ObjectPath{kDbusObjectPath});
        object_->addVTable(
                   sdbus::registerMethod("GetStatusJson").implementedAs([this]() -> std::string {
                       return cb_.get_status_json ? cb_.get_status_json() : "{}";
                   }),
                   sdbus::registerMethod("ListProfiles")
                       .implementedAs([this]() -> std::vector<std::string> {
                           return cb_.list_profiles ? cb_.list_profiles()
                                                    : std::vector<std::string>{};
                       }),
                   sdbus::registerMethod("GetProfileJson")
                       .implementedAs([this](const std::string& name) -> std::string {
                           return cb_.get_profile_json ? cb_.get_profile_json(name) : "{}";
                       }),
                   sdbus::registerMethod("SetActiveProfile")
                       .implementedAs([this](const std::string& name) -> bool {
                           return cb_.set_active_profile && cb_.set_active_profile(name);
                       }),
                   sdbus::registerMethod("SaveProfileJson")
                       .implementedAs([this](const std::string& json) -> bool {
                           return cb_.save_profile_json && cb_.save_profile_json(json);
                       }),
                   sdbus::registerMethod("DeleteProfile")
                       .implementedAs([this](const std::string& name) -> bool {
                           return cb_.delete_profile && cb_.delete_profile(name);
                       }),
                   sdbus::registerMethod("SetRgb")
                       .implementedAs([this](const std::string& hex, int brightness,
                                             bool follow_theme) -> bool {
                           return cb_.set_rgb && cb_.set_rgb(hex, brightness, follow_theme);
                       }),
                   sdbus::registerMethod("SetRgbEffect")
                       .implementedAs([this](const std::string& effect, const std::string& hex,
                                             int brightness, int speed) -> bool {
                           return cb_.set_rgb_effect &&
                                  cb_.set_rgb_effect(effect, hex, brightness, speed);
                       }),
                   sdbus::registerMethod("SetEcoMode").implementedAs([this](bool enabled) -> bool {
                       return cb_.set_eco_mode && cb_.set_eco_mode(enabled);
                   }),
                   sdbus::registerMethod("SetSleepMinutes").implementedAs([this](int mins) -> bool {
                       return cb_.set_sleep_minutes && cb_.set_sleep_minutes(mins);
                   }),
                   sdbus::registerMethod("SetSidetone").implementedAs([this](int level) -> bool {
                       return cb_.set_sidetone && cb_.set_sidetone(level);
                   }),
                   sdbus::registerMethod("TestRumble")
                       .implementedAs([this](int heavy, int light, int duration_ms) -> bool {
                           return cb_.test_rumble && cb_.test_rumble(heavy, light, duration_ms);
                       }),
                   sdbus::registerMethod("ToggleMicMute").implementedAs([this]() -> bool {
                       return cb_.toggle_mic_mute && cb_.toggle_mic_mute();
                   }),
                   sdbus::registerMethod("ToggleAudioMute").implementedAs([this]() -> bool {
                       return cb_.toggle_audio_mute && cb_.toggle_audio_mute();
                   }),
                   sdbus::registerMethod("SetLiveTelemetry")
                       .implementedAs([this](bool enabled) -> bool {
                           return cb_.set_live_telemetry && cb_.set_live_telemetry(enabled);
                       }),
                   sdbus::registerMethod("StartCalibration").implementedAs([this]() -> bool {
                       return cb_.start_calibration && cb_.start_calibration();
                   }),
                   sdbus::registerMethod("FinishCalibration").implementedAs([this]() -> bool {
                       return cb_.finish_calibration && cb_.finish_calibration();
                   }),
                   sdbus::registerMethod("ResetCalibration").implementedAs([this]() -> bool {
                       return cb_.reset_calibration && cb_.reset_calibration();
                   }),
                   sdbus::registerMethod("GetCalibrationJson")
                       .implementedAs([this]() -> std::string {
                           return cb_.get_calibration_json ? cb_.get_calibration_json() : "{}";
                       }),
                   sdbus::registerMethod("SaveCalibrationJson")
                       .implementedAs([this](const std::string& json) -> bool {
                           return cb_.save_calibration_json && cb_.save_calibration_json(json);
                       }),
                   sdbus::registerMethod("SetAutoSwitch")
                       .implementedAs([this](bool enabled) -> bool {
                           return cb_.set_auto_switch && cb_.set_auto_switch(enabled);
                       }),
                   sdbus::registerMethod("SetPassthroughMode")
                       .implementedAs([this](bool enabled) -> bool {
                           return cb_.set_passthrough_mode && cb_.set_passthrough_mode(enabled);
                       }),
                   sdbus::registerSignal("StateChanged").withParameters<std::string>("statusJson"),
                   sdbus::registerSignal("LiveInputFrame").withParameters<std::string>("frameJson"))
            .forInterface(sdbus::InterfaceName{kDbusInterfaceName});
        conn_->enterEventLoopAsync();
        return true;
    } catch (...) {
        stop();
        return false;
    }
}

void DbusServer::stop() {
    std::lock_guard<std::mutex> lock(emit_mu_);
    if (conn_) {
        try {
            conn_->leaveEventLoop();
        } catch (...) {
        }
    }
    object_.reset();
    conn_.reset();
}

void DbusServer::emit_state_changed(const std::string& status_json) {
    std::lock_guard<std::mutex> lock(emit_mu_);
    if (!object_) return;
    try {
        object_->emitSignal("StateChanged")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(status_json);
    } catch (...) {
    }
}

void DbusServer::emit_live_frame(const std::string& frame_json) {
    std::lock_guard<std::mutex> lock(emit_mu_);
    if (!object_) return;
    try {
        object_->emitSignal("LiveInputFrame")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(frame_json);
    } catch (...) {
    }
}

}  // namespace grip
