#include "app/backend_bridge.hpp"
#include "app/theme_watcher.hpp"

#include <QCommandLineParser>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>

#ifdef _WIN32
#include "app/tray_icon.hpp"
#include "common/profile.hpp"
#include "platform/win32/win_engine.hpp"

#include <QApplication>
#include <QCoreApplication>

#include <cstring>
#include <filesystem>
#include <string>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <QGuiApplication>
#endif

namespace {
#ifdef _WIN32
bool has_flag(int argc, char** argv, const char* flag) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], flag) == 0) return true;
    }
    return false;
}

std::string flag_value(int argc, char** argv, const char* flag) {
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], flag) == 0) return argv[i + 1];
    }
    return {};
}

std::filesystem::path path_from_utf8(const std::string& text) {
    if (text.empty()) return {};
    const int chars = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (chars <= 0) return std::filesystem::path(text);
    std::wstring wide(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, wide.data(), chars);
    if (!wide.empty() && wide.back() == L'\0') wide.pop_back();
    return std::filesystem::path(wide);
}

QCoreApplication* g_core = nullptr;

BOOL WINAPI console_ctrl(DWORD) {
    if (g_core) QMetaObject::invokeMethod(g_core, &QCoreApplication::quit, Qt::QueuedConnection);
    return TRUE;
}
#endif
}  // namespace

int main(int argc, char* argv[]) {
#ifdef _WIN32
    const bool headless = has_flag(argc, argv, "--headless");
    std::filesystem::path config_dir = grip::config_root_dir();
    if (const auto configured = flag_value(argc, argv, "--config-dir"); !configured.empty()) {
        config_dir = path_from_utf8(configured);
    }
    const bool no_hardware = has_flag(argc, argv, "--no-hardware");

    if (headless) {
        QCoreApplication app(argc, argv);
        g_core = &app;
        app.setApplicationName("Grip");
        app.setOrganizationName("Omarchy");
        grip::WinEngine engine(config_dir, no_hardware);
        engine.start();
        QObject::connect(&app, &QCoreApplication::aboutToQuit, [&engine] { engine.stop(); });
        SetConsoleCtrlHandler(console_ctrl, TRUE);
        return app.exec();
    }

    QApplication app(argc, argv);
    app.setApplicationName("Grip");
    app.setOrganizationName("Omarchy");
    app.setQuitOnLastWindowClosed(false);
    QQuickStyle::setStyle("Basic");

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({"no-hardware", "Do not open the controller, ViGEm, or HidHide"});
    parser.addOption({"headless", "Run the engine and named pipe without a window"});
    parser.addOption({"minimized", "Start hidden in the tray"});
    parser.addOption({"config-dir", "Configuration directory", "path"});
    parser.addOption({"smoke-exit-ms", "Exit cleanly after N ms", "ms"});
    parser.process(app);

    if (parser.isSet("config-dir")) config_dir = path_from_utf8(parser.value("config-dir").toStdString());
    grip::WinEngine engine(config_dir, parser.isSet("no-hardware") || no_hardware);
    engine.start();
    grip::BackendBridge backend(&engine, parser.isSet("minimized"));
    grip::ThemeWatcher theme;
    grip::TrayIcon tray(&backend);
    tray.show();

    QQmlApplicationEngine qml;
    qml.rootContext()->setContextProperty("Theme", &theme);
    qml.rootContext()->setContextProperty("Backend", &backend);
    qml.loadFromModule("Grip", "Main");
    if (qml.rootObjects().isEmpty()) return 1;

    QObject::connect(&app, &QCoreApplication::aboutToQuit, [&engine] { engine.stop(); });
    if (parser.isSet("smoke-exit-ms")) {
        const int ms = parser.value("smoke-exit-ms").toInt();
        QTimer::singleShot(qMax(100, ms), &app, &QApplication::quit);
    }
    return app.exec();
#else
    QGuiApplication app(argc, argv);
    app.setApplicationName("Grip");
    app.setOrganizationName("Omarchy");
    app.setDesktopFileName("org.omarchy.Grip");
    QQuickStyle::setStyle("Basic");

    QCommandLineParser parser;
    parser.addHelpOption();
    QCommandLineOption dbusOpt("dbus-address", "Custom D-Bus session address", "addr");
    QCommandLineOption smokeOpt("smoke-exit-ms", "Exit cleanly after N ms (offscreen UI test)", "ms");
    parser.addOption(dbusOpt);
    parser.addOption(smokeOpt);
    parser.process(app);

    grip::ThemeWatcher theme;
    grip::BackendBridge backend(parser.value(dbusOpt));

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("Theme", &theme);
    engine.rootContext()->setContextProperty("Backend", &backend);
    engine.loadFromModule("Grip", "Main");

    if (engine.rootObjects().isEmpty()) {
        return 1;
    }

    if (parser.isSet(smokeOpt)) {
        int ms = parser.value(smokeOpt).toInt();
        QTimer::singleShot(qMax(100, ms), &app, &QGuiApplication::quit);
    }

    return app.exec();
#endif
}
