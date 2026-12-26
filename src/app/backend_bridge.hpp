#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <memory>
#ifndef _WIN32
#include <sdbus-c++/sdbus-c++.h>
#endif

namespace grip {

#ifdef _WIN32
class WinEngine;
#endif

class BackendBridge : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool daemonOnline READ daemonOnline NOTIFY statusChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY statusChanged)
    Q_PROPERTY(QString transport READ transport NOTIFY statusChanged)
    Q_PROPERTY(int batteryPercent READ batteryPercent NOTIFY statusChanged)
    Q_PROPERTY(QString chargeState READ chargeState NOTIFY statusChanged)
    Q_PROPERTY(QString controllerFirmware READ controllerFirmware NOTIFY statusChanged)
    Q_PROPERTY(QString dongleFirmware READ dongleFirmware NOTIFY statusChanged)
    Q_PROPERTY(QString activeProfile READ activeProfile NOTIFY statusChanged)
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY profilesChanged)
    Q_PROPERTY(bool ecoMode READ ecoMode NOTIFY statusChanged)
    Q_PROPERTY(int sleepMinutes READ sleepMinutes NOTIFY statusChanged)
    Q_PROPERTY(QString rgbColor READ rgbColor NOTIFY statusChanged)
    Q_PROPERTY(int rgbBrightness READ rgbBrightness NOTIFY statusChanged)
    Q_PROPERTY(bool rgbFollowTheme READ rgbFollowTheme NOTIFY statusChanged)
    Q_PROPERTY(QString rgbEffect READ rgbEffect NOTIFY statusChanged)
    Q_PROPERTY(int rgbSpeed READ rgbSpeed NOTIFY statusChanged)
    Q_PROPERTY(int sidetoneLevel READ sidetoneLevel NOTIFY statusChanged)
    Q_PROPERTY(bool micMuted READ micMuted NOTIFY statusChanged)
    Q_PROPERTY(bool audioMuted READ audioMuted NOTIFY statusChanged)
    Q_PROPERTY(bool softwareMode READ softwareMode NOTIFY statusChanged)
    Q_PROPERTY(bool passthroughMode READ passthroughMode NOTIFY statusChanged)
    Q_PROPERTY(bool isWindows READ isWindows CONSTANT)
    Q_PROPERTY(bool vigemReady READ vigemReady NOTIFY statusChanged)
    Q_PROPERTY(bool hidhideActive READ hidhideActive NOTIFY statusChanged)
    Q_PROPERTY(bool startWithWindows READ startWithWindows NOTIFY statusChanged)
    Q_PROPERTY(bool startMinimized READ startMinimized CONSTANT)
    Q_PROPERTY(bool quitRequested READ quitRequested NOTIFY quitRequestedChanged)
    Q_PROPERTY(bool autoSwitch READ autoSwitch NOTIFY statusChanged)
    Q_PROPERTY(bool calibrating READ calibrating NOTIFY statusChanged)

    // Live 60Hz input telemetry for the interactive tester
    Q_PROPERTY(double rawLx READ rawLx NOTIFY liveFrameChanged)
    Q_PROPERTY(double rawLy READ rawLy NOTIFY liveFrameChanged)
    Q_PROPERTY(double rawRx READ rawRx NOTIFY liveFrameChanged)
    Q_PROPERTY(double rawRy READ rawRy NOTIFY liveFrameChanged)
    Q_PROPERTY(double outLx READ outLx NOTIFY liveFrameChanged)
    Q_PROPERTY(double outLy READ outLy NOTIFY liveFrameChanged)
    Q_PROPERTY(double outRx READ outRx NOTIFY liveFrameChanged)
    Q_PROPERTY(double outRy READ outRy NOTIFY liveFrameChanged)
    Q_PROPERTY(double rawLt READ rawLt NOTIFY liveFrameChanged)
    Q_PROPERTY(double rawRt READ rawRt NOTIFY liveFrameChanged)
    Q_PROPERTY(double outLt READ outLt NOTIFY liveFrameChanged)
    Q_PROPERTY(double outRt READ outRt NOTIFY liveFrameChanged)
    Q_PROPERTY(QStringList pressedButtons READ pressedButtons NOTIFY liveFrameChanged)
    Q_PROPERTY(bool shiftActive READ shiftActive NOTIFY liveFrameChanged)
    Q_PROPERTY(bool sniperActive READ sniperActive NOTIFY liveFrameChanged)
    Q_PROPERTY(int pollHz READ pollHz NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawLxInt READ rawLxInt NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawLyInt READ rawLyInt NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawRxInt READ rawRxInt NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawRyInt READ rawRyInt NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawLtInt READ rawLtInt NOTIFY liveFrameChanged)
    Q_PROPERTY(int rawRtInt READ rawRtInt NOTIFY liveFrameChanged)

    // Currently loaded profile details as a QVariantMap for QML editors
    Q_PROPERTY(QVariantMap profileData READ profileData NOTIFY profileDataChanged)

public:
#ifndef _WIN32
    explicit BackendBridge(const QString& dbus_address = {}, QObject* parent = nullptr);
#else
    explicit BackendBridge(WinEngine* engine, bool start_minimized, QObject* parent = nullptr);
#endif
    ~BackendBridge() override;

    bool daemonOnline() const { return daemon_online_; }
    bool connected() const { return connected_; }
    QString transport() const { return transport_; }
    int batteryPercent() const { return battery_percent_; }
    QString chargeState() const { return charge_state_; }
    QString controllerFirmware() const { return ctrl_fw_; }
    QString dongleFirmware() const { return dongle_fw_; }
    QString activeProfile() const { return active_profile_; }
    QStringList profiles() const { return profiles_; }
    bool ecoMode() const { return eco_mode_; }
    int sleepMinutes() const { return sleep_minutes_; }
    QString rgbColor() const { return rgb_color_; }
    int rgbBrightness() const { return rgb_brightness_; }
    bool rgbFollowTheme() const { return rgb_follow_theme_; }
    QString rgbEffect() const { return rgb_effect_; }
    int rgbSpeed() const { return rgb_speed_; }
    int sidetoneLevel() const { return sidetone_level_; }
    bool micMuted() const { return mic_muted_; }
    bool audioMuted() const { return audio_muted_; }
    bool softwareMode() const { return software_mode_; }
    bool passthroughMode() const { return passthrough_mode_; }
    bool isWindows() const {
#ifdef _WIN32
        return true;
#else
        return false;
#endif
    }
    bool vigemReady() const { return vigem_ready_; }
    bool hidhideActive() const { return hidhide_active_; }
    bool startWithWindows() const { return start_with_windows_; }
    bool startMinimized() const { return start_minimized_; }
    bool quitRequested() const { return quit_requested_; }
    bool autoSwitch() const { return auto_switch_; }
    bool calibrating() const { return calibrating_; }

    double rawLx() const { return raw_lx_; }
    double rawLy() const { return raw_ly_; }
    double rawRx() const { return raw_rx_; }
    double rawRy() const { return raw_ry_; }
    double outLx() const { return out_lx_; }
    double outLy() const { return out_ly_; }
    double outRx() const { return out_rx_; }
    double outRy() const { return out_ry_; }
    double rawLt() const { return raw_lt_; }
    double rawRt() const { return raw_rt_; }
    double outLt() const { return out_lt_; }
    double outRt() const { return out_rt_; }
    QStringList pressedButtons() const { return pressed_buttons_; }
    bool shiftActive() const { return shift_active_; }
    bool sniperActive() const { return sniper_active_; }
    int pollHz() const { return poll_hz_; }
    int rawLxInt() const { return raw_lx_i_; }
    int rawLyInt() const { return raw_ly_i_; }
    int rawRxInt() const { return raw_rx_i_; }
    int rawRyInt() const { return raw_ry_i_; }
    int rawLtInt() const { return raw_lt_i_; }
    int rawRtInt() const { return raw_rt_i_; }
    QVariantMap profileData() const { return profile_data_; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setLiveTelemetry(bool enabled);
    Q_INVOKABLE void setActiveProfile(const QString& name);
    Q_INVOKABLE void loadProfile(const QString& name);
    Q_INVOKABLE bool saveProfileMap(const QVariantMap& data);
    Q_INVOKABLE bool createProfile(const QString& name);
    Q_INVOKABLE bool deleteProfile(const QString& name);
    Q_INVOKABLE void setRgb(const QString& hex, int brightness, bool followTheme);
    Q_INVOKABLE void setRgbEffect(const QString& effect, const QString& hex, int brightness, int speed);
    Q_INVOKABLE void setEcoMode(bool enabled);
    Q_INVOKABLE void setSleepMinutes(int minutes);
    Q_INVOKABLE void setSidetone(int level);
    Q_INVOKABLE void testRumble(int heavy, int light, int durationMs);
    Q_INVOKABLE void toggleMicMute();
    Q_INVOKABLE void toggleAudioMute();
    Q_INVOKABLE void startCalibration();
    Q_INVOKABLE void finishCalibration();
    Q_INVOKABLE void resetCalibration();
    Q_INVOKABLE QVariantMap getCalibration() const;
    Q_INVOKABLE bool saveCalibration(const QVariantMap& cal);
    Q_INVOKABLE void setAutoSwitch(bool enabled);
    Q_INVOKABLE void setPassthroughMode(bool enabled);
    Q_INVOKABLE void setStartWithWindows(bool enabled);
    Q_INVOKABLE void requestQuit();
    Q_INVOKABLE void requestRaise();
    Q_INVOKABLE QVariantList curvePresetPoints(const QString& preset) const;

signals:
    void statusChanged();
    void quitRequestedChanged();
    void raiseRequested();
    void profilesChanged();
    void profileDataChanged();
    void liveFrameChanged();

private:
#ifndef _WIN32
    void connect_dbus();
#endif
    void apply_status_json(const QString& text);
    void apply_live_frame_json(const QString& text);

#ifndef _WIN32
    QString dbus_address_;
    std::unique_ptr<sdbus::IConnection> conn_;
    std::unique_ptr<sdbus::IProxy> proxy_;
#else
    WinEngine* engine_ = nullptr;
#endif

    bool daemon_online_ = false;
    bool connected_ = false;
    QString transport_ = "disconnected";
    int battery_percent_ = -1;
    QString charge_state_ = "unknown";
    QString ctrl_fw_;
    QString dongle_fw_;
    QString active_profile_ = "Default";
    QStringList profiles_{"Default"};
    bool eco_mode_ = false;
    int sleep_minutes_ = 15;
    QString rgb_color_ = "#7aa2f7";
    int rgb_brightness_ = 80;
    bool rgb_follow_theme_ = true;
    QString rgb_effect_ = "theme";
    int rgb_speed_ = 5;
    int sidetone_level_ = 0;
    bool mic_muted_ = false;
    bool audio_muted_ = false;
    bool software_mode_ = false;
    bool passthrough_mode_ = false;
    bool vigem_ready_ = false;
    bool hidhide_active_ = false;
    bool start_with_windows_ = false;
    bool start_minimized_ = false;
    bool quit_requested_ = false;
    bool auto_switch_ = true;
    bool calibrating_ = false;

    double raw_lx_ = 0, raw_ly_ = 0, raw_rx_ = 0, raw_ry_ = 0;
    double out_lx_ = 0, out_ly_ = 0, out_rx_ = 0, out_ry_ = 0;
    double raw_lt_ = 0, raw_rt_ = 0, out_lt_ = 0, out_rt_ = 0;
    QStringList pressed_buttons_;
    bool shift_active_ = false;
    bool sniper_active_ = false;
    int poll_hz_ = 0;
    int raw_lx_i_ = 0, raw_ly_i_ = 0, raw_rx_i_ = 0, raw_ry_i_ = 0;
    int raw_lt_i_ = 0, raw_rt_i_ = 0;

    QVariantMap profile_data_;
};

}  // namespace grip
