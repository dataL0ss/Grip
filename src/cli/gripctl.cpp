#include <nlohmann/json.hpp>

#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include "platform/win32/win_pipe_ipc.hpp"
#else
#include "daemon/dbus_server.hpp"

#include <sdbus-c++/sdbus-c++.h>
#endif

using json = nlohmann::json;

namespace {

struct RpcReply {
    bool ok = false;
    json result;
    std::string error;
};

#ifdef _WIN32
RpcReply pipe_call(const std::string& method, const json& params) {
    static int next_id = 1;
    json req = {{"id", next_id++}, {"method", method}, {"params", params}};
    const std::string line = grip::win_pipe_transact(req.dump());
    if (line.empty()) return {false, {}, "Grip pipe is not available"};
    auto resp = json::parse(line);
    return {resp.value("ok", false), resp.contains("result") ? resp["result"] : json(), resp.value("error", "")};
}
#else
RpcReply dbus_call(sdbus::IProxy& proxy, const std::string& method, const json& params) {
    const sdbus::InterfaceName iface{grip::kDbusInterfaceName};
    RpcReply reply;
    if (method == "GetStatusJson") {
        std::string raw;
        proxy.callMethod("GetStatusJson").onInterface(iface).storeResultsTo(raw);
        reply.ok = true;
        reply.result = raw;
    } else if (method == "ListProfiles") {
        std::vector<std::string> names;
        proxy.callMethod("ListProfiles").onInterface(iface).storeResultsTo(names);
        reply.ok = true;
        reply.result = names;
    } else if (method == "GetProfileJson") {
        std::string raw;
        proxy.callMethod("GetProfileJson").onInterface(iface).withArguments(params.value("name", "")).storeResultsTo(raw);
        reply.ok = true;
        reply.result = raw;
    } else if (method == "SetActiveProfile") {
        bool ok = false;
        proxy.callMethod("SetActiveProfile").onInterface(iface).withArguments(params.value("name", "")).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "SetRgb") {
        bool ok = false;
        proxy.callMethod("SetRgb")
            .onInterface(iface)
            .withArguments(params.value("hex", ""), params.value("brightness", 80), params.value("follow", false))
            .storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "SetEcoMode") {
        bool ok = false;
        proxy.callMethod("SetEcoMode").onInterface(iface).withArguments(params.value("enabled", false)).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "SetSleepMinutes") {
        bool ok = false;
        proxy.callMethod("SetSleepMinutes")
            .onInterface(iface)
            .withArguments(params.value("minutes", 0))
            .storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "SetSidetone") {
        bool ok = false;
        proxy.callMethod("SetSidetone").onInterface(iface).withArguments(params.value("level", 0)).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "TestRumble") {
        bool ok = false;
        proxy.callMethod("TestRumble")
            .onInterface(iface)
            .withArguments(params.value("heavy", 0), params.value("light", 0), params.value("duration_ms", 350))
            .storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "ToggleMicMute") {
        bool ok = false;
        proxy.callMethod("ToggleMicMute").onInterface(iface).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "ToggleAudioMute") {
        bool ok = false;
        proxy.callMethod("ToggleAudioMute").onInterface(iface).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "SetPassthroughMode") {
        bool ok = false;
        proxy.callMethod("SetPassthroughMode")
            .onInterface(iface)
            .withArguments(params.value("enabled", false))
            .storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "StartCalibration") {
        bool ok = false;
        proxy.callMethod("StartCalibration").onInterface(iface).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "FinishCalibration") {
        bool ok = false;
        proxy.callMethod("FinishCalibration").onInterface(iface).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else if (method == "ResetCalibration") {
        bool ok = false;
        proxy.callMethod("ResetCalibration").onInterface(iface).storeResultsTo(ok);
        reply.ok = ok;
        reply.result = ok;
    } else {
        reply.error = "unsupported method";
    }
    return reply;
}
#endif

bool parse_on(const std::string& text) { return text == "on" || text == "1" || text == "true"; }

}  // namespace

int main(int argc, char** argv) {
    std::string bus_addr;
    std::vector<std::string> args;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "--dbus-address" && i + 1 < argc) {
            bus_addr = argv[++i];
        } else {
            args.push_back(a);
        }
    }

    if (args.empty() || args[0] == "--help" || args[0] == "-h") {
        std::cout
            << "Grip CLI (gripctl)\n\n"
            << "Commands:\n"
            << "  status [--json]                     Show live controller/dongle telemetry\n"
            << "  profiles                            List saved profiles\n"
            << "  profile <name>                      Switch active profile\n"
            << "  rgb <hex> [brightness] [theme|fixed] Set lightbar RGB (e.g. rgb #7aa2f7 80 fixed)\n"
            << "  eco <on|off>                        Toggle hardware eco mode (disables rumble)\n"
            << "  sleep <minutes|off>                 Set controller auto-sleep timer\n"
            << "  sidetone <0..13|off>                Set 3.5mm headset mic sidetone\n"
            << "  rumble <heavy> <light> [ms]         Send test rumble pulse (0-255)\n"
            << "  mute-mic                            Toggle microphone mute\n"
            << "  mute-audio                          Toggle audio mute\n"
            << "  calibrate <start|finish|reset>      Hall Effect stick calibration\n"
            << "  passthrough <on|off>                Release the pad so games see bare hardware\n";
        return 0;
    }

    try {
#ifndef _WIN32
        std::unique_ptr<sdbus::IConnection> conn =
            bus_addr.empty() ? sdbus::createSessionBusConnection()
                             : sdbus::createSessionBusConnectionWithAddress(bus_addr);
        auto proxy = sdbus::createProxy(*conn, sdbus::ServiceName{grip::kDbusServiceName},
                                        sdbus::ObjectPath{grip::kDbusObjectPath});
        auto call = [&](const std::string& method, const json& params) { return dbus_call(*proxy, method, params); };
#else
        (void)bus_addr;
        auto call = [](const std::string& method, const json& params) { return pipe_call(method, params); };
#endif
        const std::string& cmd = args[0];

        if (cmd == "status") {
            auto reply = call("GetStatusJson", json::object());
            if (!reply.ok || !reply.result.is_string()) {
                std::cerr << "gripctl error: " << (reply.error.empty() ? "no status" : reply.error) << "\n";
                return 2;
            }
            const std::string raw = reply.result.get<std::string>();
            if (args.size() >= 2 && args[1] == "--json") {
                std::cout << raw << "\n";
                return 0;
            }
            auto j = json::parse(raw);
            std::cout << "Grip Status\n"
                      << "  Connected:   " << (j.value("connected", false) ? "yes" : "no") << " ("
                      << j.value("transport", "disconnected") << ")\n"
                      << "  Battery:     " << j.value("battery_percent", -1) << "% ("
                      << j.value("charge_state", "unknown") << ")\n"
                      << "  Controller:  FW " << j.value("controller_firmware", "n/a") << "\n"
                      << "  Dongle:      FW " << j.value("dongle_firmware", "n/a") << "\n"
                      << "  Profile:     " << j.value("active_profile", "Default") << "\n"
                      << "  Mode:        " << (j.value("software_mode", false) ? "Software (full)" : "Hardware") << "\n"
                      << "  Passthrough: " << (j.value("passthrough_mode", false) ? "on" : "off") << "\n"
                      << "  Eco Mode:    " << (j.value("eco_mode", false) ? "on" : "off") << "\n"
                      << "  Sleep Timer: " << j.value("sleep_minutes", 0) << " min\n"
                      << "  RGB:         " << j.value("rgb_color", "#000000") << " @ "
                      << j.value("rgb_brightness", 0) << "%"
                      << (j.value("rgb_follow_theme", false) ?
#ifdef _WIN32
                                                               " (Windows accent)"
#else
                                                               " (Omarchy theme)"
#endif
                                                               : "")
                      << "\n"
                      << "  Sidetone:    " << j.value("sidetone_level", 0) << "/13\n"
                      << "  Audio/Mic:   audio=" << (j.value("audio_muted", false) ? "muted" : "on")
                      << " mic=" << (j.value("mic_muted", false) ? "muted" : "on") << "\n";
            return 0;
        }
        if (cmd == "profiles") {
            auto reply = call("ListProfiles", json::object());
            if (!reply.ok || !reply.result.is_array()) return 2;
            for (const auto& name : reply.result) std::cout << name.get<std::string>() << "\n";
            return 0;
        }
        if (cmd == "profile" && args.size() >= 2) {
            auto reply = call("SetActiveProfile", json{{"name", args[1]}});
            std::cout << (reply.ok ? "ok\n" : "profile not found\n");
            return reply.ok ? 0 : 1;
        }
        if (cmd == "rgb" && args.size() >= 2) {
            const int brightness = (args.size() >= 3) ? std::stoi(args[2]) : 80;
            const bool follow = (args.size() >= 4 && args[3] == "theme");
            auto reply = call("SetRgb", json{{"hex", args[1]}, {"brightness", brightness}, {"follow", follow}});
            return reply.ok ? 0 : 1;
        }
        if (cmd == "eco" && args.size() >= 2) {
            auto reply = call("SetEcoMode", json{{"enabled", parse_on(args[1])}});
            return reply.ok ? 0 : 1;
        }
        if (cmd == "sleep" && args.size() >= 2) {
            const int minutes = (args[1] == "off") ? 0 : std::stoi(args[1]);
            auto reply = call("SetSleepMinutes", json{{"minutes", minutes}});
            return reply.ok ? 0 : 1;
        }
        if (cmd == "sidetone" && args.size() >= 2) {
            const int level = (args[1] == "off") ? 0 : std::stoi(args[1]);
            auto reply = call("SetSidetone", json{{"level", level}});
            return reply.ok ? 0 : 1;
        }
        if (cmd == "rumble" && args.size() >= 3) {
            const int heavy = std::stoi(args[1]);
            const int light = std::stoi(args[2]);
            const int ms = (args.size() >= 4) ? std::stoi(args[3]) : 350;
            auto reply = call("TestRumble", json{{"heavy", heavy}, {"light", light}, {"duration_ms", ms}});
            return reply.ok ? 0 : 1;
        }
        if (cmd == "mute-mic") {
            auto reply = call("ToggleMicMute", json::object());
            return reply.ok ? 0 : 1;
        }
        if (cmd == "mute-audio") {
            auto reply = call("ToggleAudioMute", json::object());
            return reply.ok ? 0 : 1;
        }
        if (cmd == "passthrough" && args.size() >= 2) {
            const bool on = parse_on(args[1]);
            auto reply = call("SetPassthroughMode", json{{"enabled", on}});
            std::cout << (reply.ok ? (on ? "passthrough on\n" : "passthrough off\n") : "failed\n");
            return reply.ok ? 0 : 1;
        }
        if (cmd == "calibrate" && args.size() >= 2) {
            std::string method;
            if (args[1] == "start") method = "StartCalibration";
            else if (args[1] == "finish") method = "FinishCalibration";
            else if (args[1] == "reset") method = "ResetCalibration";
            else return 1;
            auto reply = call(method, json::object());
            return reply.ok ? 0 : 1;
        }

        std::cerr << "Unknown or incomplete command: " << cmd << "\n";
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "gripctl error: " << e.what() << "\n";
        return 2;
    }
}
