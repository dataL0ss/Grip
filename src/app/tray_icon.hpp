#pragma once

#ifdef _WIN32

#include <QObject>

namespace grip {

class BackendBridge;

class TrayIcon : public QObject {
    Q_OBJECT
public:
    explicit TrayIcon(BackendBridge* backend, QObject* parent = nullptr);
    void show();

private:
    void build_menu();
    void rebuild_profiles();
    void sync();
    void paint_icon();

    BackendBridge* backend_ = nullptr;
    class QSystemTrayIcon* tray_ = nullptr;
    class QMenu* menu_ = nullptr;
    class QMenu* profiles_menu_ = nullptr;
    class QAction* passthrough_action_ = nullptr;
    class QAction* eco_action_ = nullptr;
    class QAction* mic_action_ = nullptr;
    class QAction* startup_action_ = nullptr;
};

}  // namespace grip

#endif
