#include "app/theme_watcher.hpp"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>
#include <QTimer>

#ifdef _WIN32
#include "common/profile.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <atomic>
#include <thread>
#endif

namespace grip {

#ifdef _WIN32
struct ThemeWatcher::WinWatch {
    std::atomic<bool> stop{false};
    std::thread thread;
    HANDLE stop_event = nullptr;
    HANDLE dwm_event = nullptr;
    HANDLE personalize_event = nullptr;
    HKEY dwm = nullptr;
    HKEY personalize = nullptr;
};
#endif

ThemeWatcher::ThemeWatcher(QObject* parent) : QObject(parent) {
#ifdef _WIN32
    reload();
    win_watch_ = new WinWatch();
    win_watch_->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    win_watch_->dwm_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    win_watch_->personalize_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    win_watch_->thread = std::thread([this] {
        RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", 0, KEY_NOTIFY, &win_watch_->dwm);
        RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_NOTIFY, &win_watch_->personalize);
        if (win_watch_->dwm) {
            RegNotifyChangeKeyValue(win_watch_->dwm, FALSE, REG_NOTIFY_CHANGE_LAST_SET, win_watch_->dwm_event, TRUE);
        }
        if (win_watch_->personalize) {
            RegNotifyChangeKeyValue(win_watch_->personalize, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                                    win_watch_->personalize_event, TRUE);
        }
        HANDLE waits[3] = {win_watch_->stop_event, win_watch_->dwm_event, win_watch_->personalize_event};
        while (!win_watch_->stop.load()) {
            const DWORD woke = WaitForMultipleObjects(3, waits, FALSE, INFINITE);
            if (woke == WAIT_OBJECT_0 || win_watch_->stop.load()) break;
            if (woke == WAIT_OBJECT_0 + 1 && win_watch_->dwm) {
                RegNotifyChangeKeyValue(win_watch_->dwm, FALSE, REG_NOTIFY_CHANGE_LAST_SET, win_watch_->dwm_event,
                                        TRUE);
            } else if (woke == WAIT_OBJECT_0 + 2 && win_watch_->personalize) {
                RegNotifyChangeKeyValue(win_watch_->personalize, FALSE, REG_NOTIFY_CHANGE_LAST_SET,
                                        win_watch_->personalize_event, TRUE);
            }
            QMetaObject::invokeMethod(this, [this] { reload(); }, Qt::QueuedConnection);
        }
    });
#else
    colors_path_ = QDir::homePath() + "/.config/omarchy/current/theme/colors.toml";
    reload();
    setup_watches();

    connect(&watcher_, &QFileSystemWatcher::fileChanged, this, [this](const QString&) {
        QTimer::singleShot(100, this, [this] {
            reload();
            setup_watches();
        });
    });
    connect(&watcher_, &QFileSystemWatcher::directoryChanged, this, [this](const QString&) {
        QTimer::singleShot(150, this, [this] {
            reload();
            setup_watches();
        });
    });
#endif
}

ThemeWatcher::~ThemeWatcher() {
#ifdef _WIN32
    if (!win_watch_) return;
    win_watch_->stop.store(true);
    if (win_watch_->stop_event) SetEvent(win_watch_->stop_event);
    if (win_watch_->thread.joinable()) win_watch_->thread.join();
    if (win_watch_->dwm) RegCloseKey(win_watch_->dwm);
    if (win_watch_->personalize) RegCloseKey(win_watch_->personalize);
    if (win_watch_->stop_event) CloseHandle(win_watch_->stop_event);
    if (win_watch_->dwm_event) CloseHandle(win_watch_->dwm_event);
    if (win_watch_->personalize_event) CloseHandle(win_watch_->personalize_event);
    delete win_watch_;
    win_watch_ = nullptr;
#endif
}

void ThemeWatcher::setup_watches() {
    QStringList paths;
    const QString omarchy_cur = QDir::homePath() + "/.config/omarchy/current";
    const QString theme_dir = omarchy_cur + "/theme";
    if (QFileInfo::exists(omarchy_cur)) paths << omarchy_cur;
    if (QFileInfo::exists(theme_dir)) paths << theme_dir;
    if (QFileInfo::exists(colors_path_)) paths << colors_path_;
    for (const auto& p : paths) {
        if (!watcher_.files().contains(p) && !watcher_.directories().contains(p)) {
            watcher_.addPath(p);
        }
    }
}

void ThemeWatcher::reload() {
#ifdef _WIN32
    bool light = false;
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", 0,
                      KEY_QUERY_VALUE, &key) == ERROR_SUCCESS) {
        DWORD value = 1;
        DWORD size = sizeof(value);
        if (RegQueryValueExW(key, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&value), &size) ==
            ERROR_SUCCESS) {
            light = value != 0;
        }
        RegCloseKey(key);
    }
    if (light) {
        bg_ = QColor("#f4f5f7");
        surface_ = QColor("#ffffff");
        surface_alt_ = QColor("#e8eaef");
        border_ = QColor("#d5d8e0");
        fg_ = QColor("#1c1e26");
        muted_ = QColor("#5c6478");
    } else {
        bg_ = QColor("#161822");
        surface_ = QColor("#1e2130");
        surface_alt_ = QColor("#262a3d");
        border_ = QColor("#343a54");
        fg_ = QColor("#e2e6f5");
        muted_ = QColor("#8b93b5");
    }
    if (auto accent = read_omarchy_accent_color()) {
        accent_ = QColor(QString::fromStdString(*accent));
    }
    emit changed();
#else
    QFile f(colors_path_);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        emit changed();
        return;
    }

    QMap<QString, QColor> map;
    QRegularExpression re(R"(^\s*([a-zA-Z0-9_]+)\s*=\s*["'](#[0-9a-fA-F]{6})["'])");
    QTextStream in(&f);
    while (!in.atEnd()) {
        auto m = re.match(in.readLine());
        if (m.hasMatch()) {
            map.insert(m.captured(1).toLower(), QColor(m.captured(2)));
        }
    }

    if (map.contains("background")) {
        bg_ = map["background"];
        bool dark = bg_.lightnessF() < 0.5;
        surface_ = dark ? bg_.lighter(122) : bg_.darker(106);
        surface_alt_ = dark ? bg_.lighter(145) : bg_.darker(114);
        border_ = dark ? bg_.lighter(185) : bg_.darker(126);
    }
    if (map.contains("foreground")) {
        fg_ = map["foreground"];
        muted_ = fg_;
        muted_.setAlphaF(0.62);
    }
    if (map.contains("accent")) accent_ = map["accent"];
    else if (map.contains("color4")) accent_ = map["color4"];

    if (map.contains("color2")) success_ = map["color2"];
    if (map.contains("color3")) warning_ = map["color3"];
    if (map.contains("color1")) danger_ = map["color1"];

    emit changed();
#endif
}

}  // namespace grip
