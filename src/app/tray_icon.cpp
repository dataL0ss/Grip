#include "app/tray_icon.hpp"

#ifdef _WIN32

#include "app/backend_bridge.hpp"

#include <QAction>
#include <QApplication>
#include <QCoreApplication>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QSystemTrayIcon>

namespace grip {

TrayIcon::TrayIcon(BackendBridge* backend, QObject* parent) : QObject(parent), backend_(backend) {
    tray_ = new QSystemTrayIcon(this);
    build_menu();
    tray_->setContextMenu(menu_);
    connect(tray_, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            backend_->requestRaise();
        }
    });
    connect(backend_, &BackendBridge::statusChanged, this, [this] { sync(); });
    connect(backend_, &BackendBridge::profilesChanged, this, [this] { rebuild_profiles(); });
    sync();
}

void TrayIcon::show() { tray_->show(); }

void TrayIcon::build_menu() {
    menu_ = new QMenu();
    auto* show_action = menu_->addAction("Show Grip");
    connect(show_action, &QAction::triggered, this, [this] { backend_->requestRaise(); });
    menu_->addSeparator();
    profiles_menu_ = menu_->addMenu("Profiles");
    rebuild_profiles();
    menu_->addSeparator();

    passthrough_action_ = menu_->addAction("Hardware Passthrough");
    passthrough_action_->setCheckable(true);
    connect(passthrough_action_, &QAction::toggled, this, [this](bool on) { backend_->setPassthroughMode(on); });

    eco_action_ = menu_->addAction("Eco Mode");
    eco_action_->setCheckable(true);
    connect(eco_action_, &QAction::toggled, this, [this](bool on) { backend_->setEcoMode(on); });

    mic_action_ = menu_->addAction("Mute Microphone");
    mic_action_->setCheckable(true);
    connect(mic_action_, &QAction::toggled, this, [this](bool) { backend_->toggleMicMute(); });

    auto* rumble = menu_->addAction("Test Rumble");
    connect(rumble, &QAction::triggered, this, [this] { backend_->testRumble(180, 180, 400); });

    startup_action_ = menu_->addAction("Start with Windows");
    startup_action_->setCheckable(true);
    connect(startup_action_, &QAction::toggled, this, [this](bool on) { backend_->setStartWithWindows(on); });

    menu_->addSeparator();
    auto* quit = menu_->addAction("Quit");
    connect(quit, &QAction::triggered, this, [this] {
        backend_->requestQuit();
        QCoreApplication::quit();
    });
}

void TrayIcon::rebuild_profiles() {
    if (!profiles_menu_) return;
    profiles_menu_->clear();
    for (const auto& name : backend_->profiles()) {
        auto* action = profiles_menu_->addAction(name);
        connect(action, &QAction::triggered, this, [this, name] { backend_->setActiveProfile(name); });
    }
}

void TrayIcon::sync() {
    if (passthrough_action_) {
        QSignalBlocker block(passthrough_action_);
        passthrough_action_->setChecked(backend_->passthroughMode());
    }
    if (eco_action_) {
        QSignalBlocker block(eco_action_);
        eco_action_->setChecked(backend_->ecoMode());
    }
    if (mic_action_) {
        QSignalBlocker block(mic_action_);
        mic_action_->setChecked(backend_->micMuted());
    }
    if (startup_action_) {
        QSignalBlocker block(startup_action_);
        startup_action_->setChecked(backend_->startWithWindows());
    }
    QString tip = backend_->connected()
                      ? QString("Grip · %1 · %2%").arg(backend_->activeProfile()).arg(backend_->batteryPercent())
                      : QString("Grip · disconnected");
    if (backend_->passthroughMode()) tip += " · passthrough";
    tray_->setToolTip(tip);
    paint_icon();
}

void TrayIcon::paint_icon() {
    QPixmap pm(32, 32);
    pm.fill(Qt::transparent);
    QPainter painter(&pm);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    painter.setBrush(backend_->connected() ? QColor("#9ece6a") : QColor("#7aa2f7"));
    painter.drawEllipse(1, 1, 30, 30);
    tray_->setIcon(QIcon(pm));
}

}  // namespace grip

#endif
