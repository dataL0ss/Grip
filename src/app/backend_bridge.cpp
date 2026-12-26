#include "app/backend_bridge.hpp"
#include "common/analog_math.hpp"
#include "common/profile.hpp"
#ifndef _WIN32
#include "daemon/dbus_server.hpp"
#endif

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QTimer>

namespace grip {

#ifndef _WIN32
BackendBridge::BackendBridge(const QString& dbus_address, QObject* parent)
    : QObject(parent), dbus_address_(dbus_address) {
    connect_dbus();
    refresh();
    setLiveTelemetry(true);

    // Watchdog timer: detects daemon stop/restart (e.g. during grip-fw-vm)
    // and automatically re-enables live telemetry + refreshes status.
    auto* retry = new QTimer(this);
    retry->setInterval(2000);
    connect(retry, &QTimer::timeout, this, [this] {
        if (!proxy_) {
            connect_dbus();
        }
        if (!proxy_) return;
        try {
            const sdbus::InterfaceName iface{kDbusInterfaceName};
            std::string status_raw;
            proxy_->callMethod("GetStatusJson").onInterface(iface).storeResultsTo(status_raw);
            bool was_offline = !daemon_online_;
            auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(status_raw));
            bool live_on = doc.isObject() && doc.object().value("live_telemetry").toBool(false);
            if (was_offline || !live_on) {
                daemon_online_ = true;
                apply_status_json(QString::fromStdString(status_raw));
                refresh();
                setLiveTelemetry(true);
            }
        } catch (...) {
            if (daemon_online_) {
                daemon_online_ = false;
                connected_ = false;
                emit statusChanged();
            }
        }
    });
    retry->start();
}

BackendBridge::~BackendBridge() {
    setLiveTelemetry(false);
    if (conn_) {
        try {
            conn_->leaveEventLoop();
        } catch (...) {
        }
    }
    proxy_.reset();
    conn_.reset();
}

void BackendBridge::connect_dbus() {
    try {
        if (conn_) {
            conn_->leaveEventLoop();
            proxy_.reset();
            conn_.reset();
        }
        conn_ = dbus_address_.isEmpty()
                    ? sdbus::createSessionBusConnection()
                    : sdbus::createSessionBusConnectionWithAddress(dbus_address_.toStdString());
        proxy_ = sdbus::createProxy(*conn_, sdbus::ServiceName{kDbusServiceName},
                                    sdbus::ObjectPath{kDbusObjectPath});
        const sdbus::InterfaceName iface{kDbusInterfaceName};

        proxy_->uponSignal("StateChanged").onInterface(iface).call([this](const std::string& json) {
            QString q = QString::fromStdString(json);
            QMetaObject::invokeMethod(this, [this, q] { apply_status_json(q); }, Qt::QueuedConnection);
        });
        proxy_->uponSignal("LiveInputFrame").onInterface(iface).call([this](const std::string& json) {
            QString q = QString::fromStdString(json);
            QMetaObject::invokeMethod(this, [this, q] { apply_live_frame_json(q); }, Qt::QueuedConnection);
        });
        conn_->enterEventLoopAsync();
    } catch (...) {
        daemon_online_ = false;
        emit statusChanged();
    }
}

void BackendBridge::refresh() {
    if (!proxy_) {
        daemon_online_ = false;
        emit statusChanged();
        return;
    }
    try {
        const sdbus::InterfaceName iface{kDbusInterfaceName};
        std::string status_raw;
        proxy_->callMethod("GetStatusJson").onInterface(iface).storeResultsTo(status_raw);
        daemon_online_ = true;
        apply_status_json(QString::fromStdString(status_raw));

        std::vector<std::string> profs;
        proxy_->callMethod("ListProfiles").onInterface(iface).storeResultsTo(profs);
        QStringList qprofs;
        for (const auto& p : profs) qprofs << QString::fromStdString(p);
        if (qprofs != profiles_) {
            profiles_ = qprofs;
            emit profilesChanged();
        }
        loadProfile(active_profile_);
    } catch (...) {
        daemon_online_ = false;
        // Fallback to local profile file so UI remains inspectable even if daemon stopped
        auto def = make_default_profile();
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(profile_to_json(def)));
        profile_data_ = doc.object().toVariantMap();
        emit profileDataChanged();
        emit statusChanged();
    }
}

#endif  // !_WIN32

void BackendBridge::apply_status_json(const QString& text) {
    auto doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isObject()) return;
    auto o = doc.object();
    QString prev_prof = active_profile_;
    connected_ = o.value("connected").toBool();
    transport_ = o.value("transport").toString("disconnected");
    battery_percent_ = o.value("battery_percent").toInt(-1);
    charge_state_ = o.value("charge_state").toString("unknown");
    ctrl_fw_ = o.value("controller_firmware").toString();
    dongle_fw_ = o.value("dongle_firmware").toString();
    active_profile_ = o.value("active_profile").toString("Default");
    eco_mode_ = o.value("eco_mode").toBool();
    sleep_minutes_ = o.value("sleep_minutes").toInt(15);
    rgb_color_ = o.value("rgb_color").toString("#7aa2f7");
    rgb_brightness_ = o.value("rgb_brightness").toInt(80);
    rgb_follow_theme_ = o.value("rgb_follow_theme").toBool(true);
    rgb_effect_ = o.value("rgb_effect").toString(rgb_follow_theme_ ? "theme" : "static");
    rgb_speed_ = o.value("rgb_speed").toInt(5);
    sidetone_level_ = o.value("sidetone_level").toInt(0);
    mic_muted_ = o.value("mic_muted").toBool();
    audio_muted_ = o.value("audio_muted").toBool();
    software_mode_ = o.value("software_mode").toBool();
    passthrough_mode_ = o.value("passthrough_mode").toBool();
    vigem_ready_ = o.value("vigem_ready").toBool();
    hidhide_active_ = o.value("hidhide_active").toBool();
    auto_switch_ = o.value("auto_switch").toBool(true);
    calibrating_ = o.value("calibrating").toBool(false);
    daemon_online_ = true;
    emit statusChanged();

    if (prev_prof != active_profile_) {
        loadProfile(active_profile_);
    }
}

void BackendBridge::apply_live_frame_json(const QString& text) {
    auto doc = QJsonDocument::fromJson(text.toUtf8());
    if (!doc.isObject()) return;
    auto o = doc.object();
    raw_lx_i_ = o.value("raw_lx").toInt();
    raw_ly_i_ = o.value("raw_ly").toInt();
    raw_rx_i_ = o.value("raw_rx").toInt();
    raw_ry_i_ = o.value("raw_ry").toInt();
    raw_lt_i_ = o.value("raw_lt").toInt();
    raw_rt_i_ = o.value("raw_rt").toInt();
    raw_lx_ = raw_lx_i_ / 32768.0;
    raw_ly_ = raw_ly_i_ / 32768.0;
    raw_rx_ = raw_rx_i_ / 32768.0;
    raw_ry_ = raw_ry_i_ / 32768.0;
    out_lx_ = o.value("out_lx").toDouble() / 32768.0;
    out_ly_ = o.value("out_ly").toDouble() / 32768.0;
    out_rx_ = o.value("out_rx").toDouble() / 32768.0;
    out_ry_ = o.value("out_ry").toDouble() / 32768.0;
    raw_lt_ = raw_lt_i_ / 1023.0;
    raw_rt_ = raw_rt_i_ / 1023.0;
    out_lt_ = o.value("out_lt").toDouble() / 255.0;
    out_rt_ = o.value("out_rt").toDouble() / 255.0;
    shift_active_ = o.value("shift").toBool();
    sniper_active_ = o.value("sniper").toBool();
    poll_hz_ = o.value("poll_hz").toInt();

    QStringList btns;
    for (const auto& v : o.value("pressed").toArray()) btns << v.toString();
    pressed_buttons_ = btns;
    emit liveFrameChanged();
}

#ifndef _WIN32
void BackendBridge::setLiveTelemetry(bool enabled) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetLiveTelemetry")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(enabled)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setActiveProfile(const QString& name) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetActiveProfile")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(name.toStdString())
            .storeResultsTo(ok);
        if (ok) loadProfile(name);
    } catch (...) {
    }
}

void BackendBridge::loadProfile(const QString& name) {
    if (!proxy_) return;
    try {
        std::string raw;
        proxy_->callMethod("GetProfileJson")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(name.toStdString())
            .storeResultsTo(raw);
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(raw));
        if (doc.isObject()) {
            profile_data_ = doc.object().toVariantMap();
            emit profileDataChanged();
        }
    } catch (...) {
    }
}

bool BackendBridge::saveProfileMap(const QVariantMap& data) {
    if (!proxy_) return false;
    try {
        auto doc = QJsonDocument(QJsonObject::fromVariantMap(data));
        bool ok = false;
        proxy_->callMethod("SaveProfileJson")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(doc.toJson(QJsonDocument::Compact).toStdString())
            .storeResultsTo(ok);
        if (ok) {
            profile_data_ = data;
            emit profileDataChanged();
            refresh();
        }
        return ok;
    } catch (...) {
        return false;
    }
}

bool BackendBridge::createProfile(const QString& name) {
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return false;
    QVariantMap copy = profile_data_;
    if (copy.isEmpty()) {
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(profile_to_json(make_default_profile())));
        copy = doc.object().toVariantMap();
    }
    copy["name"] = trimmed;
    copy["match_classes"] = QVariantList{};
    copy["match_titles"] = QVariantList{};
    if (saveProfileMap(copy)) {
        setActiveProfile(trimmed);
        return true;
    }
    return false;
}

bool BackendBridge::deleteProfile(const QString& name) {
    if (!proxy_ || name == "Default") return false;
    try {
        bool ok = false;
        proxy_->callMethod("DeleteProfile")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(name.toStdString())
            .storeResultsTo(ok);
        if (ok) refresh();
        return ok;
    } catch (...) {
        return false;
    }
}

void BackendBridge::setRgb(const QString& hex, int brightness, bool followTheme) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetRgb")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(hex.toStdString(), brightness, followTheme)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setRgbEffect(const QString& effect, const QString& hex, int brightness, int speed) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetRgbEffect")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(effect.toStdString(), hex.toStdString(), brightness, speed)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setEcoMode(bool enabled) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetEcoMode")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(enabled)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setSleepMinutes(int minutes) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetSleepMinutes")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(minutes)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setSidetone(int level) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetSidetone")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(level)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::testRumble(int heavy, int light, int durationMs) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("TestRumble")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(heavy, light, durationMs)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::toggleMicMute() {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("ToggleMicMute")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::toggleAudioMute() {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("ToggleAudioMute")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::startCalibration() {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("StartCalibration")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::finishCalibration() {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("FinishCalibration")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::resetCalibration() {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("ResetCalibration")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(ok);
    } catch (...) {
    }
}

QVariantMap BackendBridge::getCalibration() const {
    if (!proxy_) return {};
    try {
        std::string raw;
        proxy_->callMethod("GetCalibrationJson")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .storeResultsTo(raw);
        auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(raw));
        if (doc.isObject()) return doc.object().toVariantMap();
    } catch (...) {
    }
    return {};
}

bool BackendBridge::saveCalibration(const QVariantMap& cal) {
    if (!proxy_) return false;
    try {
        auto doc = QJsonDocument(QJsonObject::fromVariantMap(cal));
        bool ok = false;
        proxy_->callMethod("SaveCalibrationJson")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(doc.toJson(QJsonDocument::Compact).toStdString())
            .storeResultsTo(ok);
        return ok;
    } catch (...) {
        return false;
    }
}

void BackendBridge::setPassthroughMode(bool enabled) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetPassthroughMode")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(enabled)
            .storeResultsTo(ok);
    } catch (...) {
    }
}

void BackendBridge::setStartWithWindows(bool) {}
#endif  // !_WIN32

void BackendBridge::requestQuit() {
    if (!quit_requested_) {
        quit_requested_ = true;
        emit quitRequestedChanged();
    }
}

void BackendBridge::requestRaise() {
    emit raiseRequested();
}

#ifndef _WIN32
void BackendBridge::setAutoSwitch(bool enabled) {
    if (!proxy_) return;
    try {
        bool ok = false;
        proxy_->callMethod("SetAutoSwitch")
            .onInterface(sdbus::InterfaceName{kDbusInterfaceName})
            .withArguments(enabled)
            .storeResultsTo(ok);
    } catch (...) {
    }
}
#endif  // !_WIN32

QVariantList BackendBridge::curvePresetPoints(const QString& preset) const {
    auto pts = curve_for_preset(preset.toStdString());
    QVariantList out;
    for (const auto& pt : pts) {
        QVariantMap m;
        m["x"] = pt.x;
        m["y"] = pt.y;
        out << m;
    }
    return out;
}

}  // namespace grip
