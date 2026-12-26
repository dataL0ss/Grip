#include "app/backend_bridge.hpp"

#ifdef _WIN32

#include "common/profile.hpp"
#include "platform/win32/win_engine.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace grip {
namespace {

bool run_key_present() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_QUERY_VALUE,
                      &key) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    const LONG rc = RegQueryValueExW(key, L"Grip", nullptr, &type, nullptr, &size);
    RegCloseKey(key);
    return rc == ERROR_SUCCESS && type == REG_SZ && size > sizeof(wchar_t);
}

}  // namespace

BackendBridge::BackendBridge(WinEngine* engine, bool start_minimized, QObject* parent)
    : QObject(parent), engine_(engine), start_minimized_(start_minimized) {
    start_with_windows_ = run_key_present();
    if (engine_) {
        engine_->set_status_handler([this](std::string json) {
            const QString text = QString::fromStdString(json);
            QMetaObject::invokeMethod(this, [this, text] { apply_status_json(text); }, Qt::QueuedConnection);
        });
        engine_->set_frame_handler([this](std::string json) {
            const QString text = QString::fromStdString(json);
            QMetaObject::invokeMethod(this, [this, text] { apply_live_frame_json(text); }, Qt::QueuedConnection);
        });
    }
    refresh();
    setLiveTelemetry(true);
}

BackendBridge::~BackendBridge() {
    setLiveTelemetry(false);
}

void BackendBridge::refresh() {
    if (!engine_) {
        daemon_online_ = false;
        emit statusChanged();
        return;
    }
    daemon_online_ = true;
    apply_status_json(QString::fromStdString(engine_->status_json()));
    QStringList names;
    for (const auto& name : engine_->list_profiles()) names << QString::fromStdString(name);
    if (names != profiles_) {
        profiles_ = names;
        emit profilesChanged();
    }
    loadProfile(active_profile_);
}

void BackendBridge::setLiveTelemetry(bool enabled) {
    if (engine_) engine_->set_live(enabled);
}

void BackendBridge::setActiveProfile(const QString& name) {
    if (!engine_) return;
    if (engine_->set_active_profile(name.toStdString())) loadProfile(name);
}

void BackendBridge::loadProfile(const QString& name) {
    if (!engine_) return;
    const auto raw = engine_->profile_json(name.toStdString());
    auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(raw));
    if (doc.isObject()) {
        profile_data_ = doc.object().toVariantMap();
        emit profileDataChanged();
    }
}

bool BackendBridge::saveProfileMap(const QVariantMap& data) {
    if (!engine_) return false;
    const auto doc = QJsonDocument(QJsonObject::fromVariantMap(data));
    const bool ok = engine_->save_profile_json(doc.toJson(QJsonDocument::Compact).toStdString());
    if (ok) {
        profile_data_ = data;
        emit profileDataChanged();
        refresh();
    }
    return ok;
}

bool BackendBridge::createProfile(const QString& name) {
    const QString trimmed = name.trimmed();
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
    if (!engine_ || name == "Default") return false;
    const bool ok = engine_->delete_profile(name.toStdString());
    if (ok) refresh();
    return ok;
}

void BackendBridge::setRgb(const QString& hex, int brightness, bool followTheme) {
    if (engine_) engine_->set_rgb(hex.toStdString(), brightness, followTheme);
}

void BackendBridge::setRgbEffect(const QString& effect, const QString& hex, int brightness, int speed) {
    if (engine_) engine_->set_rgb_effect(effect.toStdString(), hex.toStdString(), brightness, speed);
}

void BackendBridge::setEcoMode(bool enabled) {
    if (engine_) engine_->set_eco(enabled);
}

void BackendBridge::setSleepMinutes(int minutes) {
    if (engine_) engine_->set_sleep(minutes);
}

void BackendBridge::setSidetone(int level) {
    if (engine_) engine_->set_sidetone(level);
}

void BackendBridge::testRumble(int heavy, int light, int durationMs) {
    if (engine_) engine_->test_rumble(heavy, light, durationMs);
}

void BackendBridge::toggleMicMute() {
    if (engine_) engine_->toggle_mic();
}

void BackendBridge::toggleAudioMute() {
    if (engine_) engine_->toggle_audio();
}

void BackendBridge::startCalibration() {
    if (engine_) engine_->start_cal();
}

void BackendBridge::finishCalibration() {
    if (engine_) engine_->finish_cal();
}

void BackendBridge::resetCalibration() {
    if (engine_) engine_->reset_cal();
}

QVariantMap BackendBridge::getCalibration() const {
    if (!engine_) return {};
    auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(engine_->calibration_json()));
    if (doc.isObject()) return doc.object().toVariantMap();
    return {};
}

bool BackendBridge::saveCalibration(const QVariantMap& cal) {
    if (!engine_) return false;
    const auto doc = QJsonDocument(QJsonObject::fromVariantMap(cal));
    return engine_->save_calibration_json(doc.toJson(QJsonDocument::Compact).toStdString());
}

void BackendBridge::setPassthroughMode(bool enabled) {
    if (engine_) engine_->set_passthrough(enabled);
}

void BackendBridge::setStartWithWindows(bool enabled) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE,
                      &key) != ERROR_SUCCESS) {
        return;
    }
    if (enabled) {
        wchar_t path[MAX_PATH] = {};
        const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (length > 0 && length < MAX_PATH) {
            const std::wstring command = L"\"" + std::wstring(path) + L"\" --minimized";
            RegSetValueExW(key, L"Grip", 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                           static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
            start_with_windows_ = true;
        }
    } else {
        RegDeleteValueW(key, L"Grip");
        start_with_windows_ = false;
    }
    RegCloseKey(key);
    emit statusChanged();
}

void BackendBridge::setAutoSwitch(bool enabled) {
    if (engine_) engine_->set_auto_switch(enabled);
}

}  // namespace grip

#endif
