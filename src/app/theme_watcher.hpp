#pragma once

#include <QColor>
#include <QFileSystemWatcher>
#include <QObject>
#include <QString>

namespace grip {

class ThemeWatcher : public QObject {
    Q_OBJECT
    Q_PROPERTY(QColor background READ background NOTIFY changed)
    Q_PROPERTY(QColor surface READ surface NOTIFY changed)
    Q_PROPERTY(QColor surfaceAlt READ surfaceAlt NOTIFY changed)
    Q_PROPERTY(QColor border READ border NOTIFY changed)
    Q_PROPERTY(QColor foreground READ foreground NOTIFY changed)
    Q_PROPERTY(QColor muted READ muted NOTIFY changed)
    Q_PROPERTY(QColor accent READ accent NOTIFY changed)
    Q_PROPERTY(QColor success READ success NOTIFY changed)
    Q_PROPERTY(QColor warning READ warning NOTIFY changed)
    Q_PROPERTY(QColor danger READ danger NOTIFY changed)

public:
    explicit ThemeWatcher(QObject* parent = nullptr);

    QColor background() const { return bg_; }
    QColor surface() const { return surface_; }
    QColor surfaceAlt() const { return surface_alt_; }
    QColor border() const { return border_; }
    QColor foreground() const { return fg_; }
    QColor muted() const { return muted_; }
    QColor accent() const { return accent_; }
    QColor success() const { return success_; }
    QColor warning() const { return warning_; }
    QColor danger() const { return danger_; }

    ~ThemeWatcher() override;

    Q_INVOKABLE void reload();

signals:
    void changed();

private:
    void setup_watches();
#ifdef _WIN32
    struct WinWatch;
    WinWatch* win_watch_ = nullptr;
#endif

    QFileSystemWatcher watcher_;
    QString colors_path_;
    QColor bg_{"#161822"};
    QColor surface_{"#1e2130"};
    QColor surface_alt_{"#262a3d"};
    QColor border_{"#343a54"};
    QColor fg_{"#e2e6f5"};
    QColor muted_{"#8b93b5"};
    QColor accent_{"#7aa2f7"};
    QColor success_{"#9ece6a"};
    QColor warning_{"#e0af68"};
    QColor danger_{"#f7768e"};
};

}  // namespace grip
