import QtQuick
import Quickshell
import Quickshell.Io

Item {
    id: svc
    visible: false

    property bool daemonOnline: false
    property bool connected: false
    property string transport: "disconnected"
    property int batteryPercent: -1
    property string chargeState: "unknown"
    property string controllerFirmware: ""
    property string dongleFirmware: ""
    property string activeProfile: "Default"
    property var profiles: ["Default"]
    property bool ecoMode: false
    property bool passthroughMode: false
    property bool micMuted: false
    property bool audioMuted: false
    property int sidetoneLevel: 0

    readonly property bool lowBattery: connected && batteryPercent >= 0 && batteryPercent <= 20 && chargeState !== "charging"
    readonly property string ctlBin: Quickshell.env("HOME") + "/.local/bin/gripctl"
    readonly property string appBin: Quickshell.env("HOME") + "/.local/bin/grip-app"

    property var actionQueue: []
    property bool lastActionAsync: false
    property bool refreshPending: false

    function refresh(includeProfiles) {
        if (statusProc.running) {
            refreshPending = true
        } else {
            statusProc.running = true
        }
        if (includeProfiles && !profilesProc.running) profilesProc.running = true
    }

    function pumpActions() {
        if (actionProc.running || actionQueue.length === 0) return
        var nextArgs = actionQueue.shift()
        lastActionAsync = (nextArgs[0] === "mute-mic" || nextArgs[0] === "mute-audio")
        actionProc.command = [ctlBin].concat(nextArgs)
        actionProc.running = true
    }

    function runAction(args) {
        actionQueue.push(args)
        pumpActions()
    }

    function setProfile(name) { runAction(["profile", name]) }
    function toggleEco() {
        ecoMode = !ecoMode
        runAction(["eco", ecoMode ? "on" : "off"])
    }
    function togglePassthrough() {
        passthroughMode = !passthroughMode
        runAction(["passthrough", passthroughMode ? "on" : "off"])
    }
    function toggleMicMute() {
        micMuted = !micMuted
        runAction(["mute-mic"])
    }
    function testRumble() { runAction(["rumble", "170", "130", "250"]) }

    function cycleProfile() {
        if (!profiles || profiles.length <= 1) return
        var idx = profiles.indexOf(activeProfile)
        var next = profiles[(idx + 1) % profiles.length]
        activeProfile = next
        setProfile(next)
    }

    function openApp() {
        Quickshell.execDetached([appBin])
    }

    Timer {
        interval: svc.connected ? 4000 : 10000
        running: true
        repeat: true
        triggeredOnStart: true
        onTriggered: svc.refresh(svc.profiles.length <= 1)
    }

    Process {
        id: statusProc
        command: [svc.ctlBin, "status", "--json"]
        stdout: SplitParser {
            splitMarker: ""
            onRead: function(data) {
                try {
                    var j = JSON.parse(data.trim())
                    svc.daemonOnline = true
                    svc.connected = !!j.connected
                    svc.transport = j.transport || "disconnected"
                    svc.batteryPercent = (j.battery_percent !== undefined) ? j.battery_percent : -1
                    svc.chargeState = j.charge_state || "unknown"
                    svc.controllerFirmware = j.controller_firmware || ""
                    svc.dongleFirmware = j.dongle_firmware || ""
                    svc.activeProfile = j.active_profile || "Default"
                    svc.ecoMode = !!j.eco_mode
                    svc.passthroughMode = !!j.passthrough_mode
                    svc.micMuted = !!j.mic_muted
                    svc.audioMuted = !!j.audio_muted
                    svc.sidetoneLevel = j.sidetone_level || 0
                } catch (e) {
                    svc.daemonOnline = false
                }
            }
        }
        onExited: function(code) {
            if (code !== 0) {
                svc.daemonOnline = false
                svc.connected = false
            }
            if (svc.refreshPending) {
                svc.refreshPending = false
                Qt.callLater(svc.refresh)
            }
        }
    }

    Timer {
        id: delayedRefreshTimer
        interval: 200
        repeat: false
        onTriggered: svc.refresh()
    }

    Process {
        id: profilesProc
        command: [svc.ctlBin, "profiles"]
        stdout: SplitParser {
            splitMarker: ""
            onRead: function(data) {
                var lines = data.trim().split("\n").filter(function(s) { return s.length > 0 })
                if (lines.length > 0) svc.profiles = lines
            }
        }
    }

    Process {
        id: actionProc
        onExited: function(code) {
            if (svc.actionQueue.length > 0) {
                svc.pumpActions()
            } else if (svc.lastActionAsync && code === 0) {
                delayedRefreshTimer.restart()
            } else {
                svc.refresh(true)
            }
        }
    }
}
