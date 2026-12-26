pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import qs.Commons
import qs.Commons as Commons
import qs.Ui

Panel {
    id: root
    moduleName: "datal0ss.grip"
    ipcTarget: "grip"
    manageIpc: false

    readonly property var hideSetting: setting("hideWhenDisconnected", false)
    readonly property bool hideWhenDisconnected: typeof hideSetting === "boolean" ? hideSetting : false
    readonly property var percentSetting: setting("showBatteryPercent", true)
    readonly property bool showBatteryPercent: typeof percentSetting === "boolean" ? percentSetting : true

    readonly property color popupFg: Commons.Color.popups.text
    readonly property color popupBg: Commons.Color.popups.background
    readonly property color accentCol: Commons.Color.accent
    readonly property color urgentCol: Commons.Color.urgent
    readonly property color quietFg: Qt.rgba(popupFg.r, popupFg.g, popupFg.b, 0.62)
    readonly property color surfaceBg: Qt.rgba(popupFg.r, popupFg.g, popupFg.b, 0.08)
    readonly property color sepCol: Qt.rgba(popupFg.r, popupFg.g, popupFg.b, 0.16)

    readonly property string barPercent: (showBatteryPercent && svc.connected && svc.batteryPercent >= 0)
        ? (svc.batteryPercent + "%") : ""
    readonly property string barTooltip: {
        if (!svc.daemonOnline) return "Grip daemon offline"
        if (!svc.connected) return svc.transport === "dongle_idle"
            ? "SCUF Envision Pro V2 — Dongle idle (controller sleeping)"
            : "SCUF Envision Pro V2 — Disconnected"
        var mode = svc.transport === "wireless" ? "Slipstream" : "Wired"
        var batt = svc.batteryPercent >= 0 ? (" · " + svc.batteryPercent + "%") : ""
        return "SCUF Envision Pro V2 (" + mode + batt + ") · " + svc.activeProfile
    }

    visible: !hideWhenDisconnected || svc.connected
    implicitWidth: button.implicitWidth
    implicitHeight: button.implicitHeight

    onOpenedChanged: if (opened) svc.refresh(true)

    Service { id: svc }

    Commons.ShellIpc {
        target: root.ipcTarget
        function open(): void { root.open() }
        function close(): void { root.close() }
        function toggle(): void { root.toggle() }
        function refresh(): string { svc.refresh(); return "ok" }
        function cycleProfile(): string { svc.cycleProfile(); return "ok" }
    }

    BarIconButton {
        id: button
        anchors.fill: parent
        bar: root.bar
        foreground: svc.lowBattery ? root.urgentCol
                  : (svc.connected ? Commons.Color.bar.text
                  : Qt.rgba(Commons.Color.bar.text.r, Commons.Color.bar.text.g, Commons.Color.bar.text.b, 0.45))
        slotSize: Style.bar.iconSlot * (root.barPercent !== "" ? 2.2 : 1)
        tooltipText: root.barTooltip
        iconComponent: Component { Item {} }

        RowLayout {
            anchors.centerIn: parent
            spacing: 4

            Text {
                text: "󰊗"
                font.family: button.fontFamily
                font.pixelSize: button.iconSize
                color: button.foreground
            }
            Text {
                visible: root.barPercent !== ""
                text: root.barPercent
                font.family: button.fontFamily
                font.pixelSize: button.fontSize
                color: button.foreground
            }
        }

        onPressed: function(buttonCode) {
            if (buttonCode === Qt.RightButton) svc.cycleProfile()
            else root.toggle()
        }
    }

    KeyboardPanel {
        id: panel
        anchorItem: button
        owner: root
        bar: root.bar
        open: root.opened
        contentWidth: panel.fittedContentWidth(Style.space(320))
        contentHeight: panel.fittedContentHeight(panel.loadedContentHeight)

        content: Item {
            implicitHeight: contentCol.implicitHeight

            ColumnLayout {
                id: contentCol
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                spacing: Style.spacing.md

                // Header
                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout {
                        spacing: 2
                        Text {
                            text: "Grip"
                            color: root.popupFg
                            font.family: Style.font.family
                            font.pixelSize: 15
                            font.bold: true
                        }
                        Text {
                            text: svc.connected
                                  ? ((svc.transport === "wireless" ? "Slipstream Wireless" : "Wired USB-C")
                                     + (svc.batteryPercent >= 0 ? (" · " + svc.batteryPercent + "% (" + svc.chargeState + ")") : ""))
                                  : (svc.transport === "dongle_idle" ? "Dongle Idle (Controller Asleep)"
                                     : (svc.daemonOnline ? "Disconnected" : "Daemon Offline"))
                            color: svc.lowBattery ? root.urgentCol : root.quietFg
                            font.family: Style.font.family
                            font.pixelSize: 12
                        }
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        width: 10; height: 10; radius: 5
                        color: svc.connected ? root.accentCol : root.quietFg
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: root.sepCol }

                // Profile switcher
                Text {
                    text: "PROFILE"
                    color: root.quietFg
                    font.family: Style.font.family
                    font.pixelSize: 10
                    font.bold: true
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 6
                    Repeater {
                        model: svc.profiles
                        delegate: Rectangle {
                            required property string modelData
                            height: 28
                            width: profText.implicitWidth + 18
                            radius: 6
                            color: modelData === svc.activeProfile ? root.accentCol : root.surfaceBg
                            Text {
                                id: profText
                                anchors.centerIn: parent
                                text: parent.modelData
                                color: parent.modelData === svc.activeProfile ? root.popupBg : root.popupFg
                                font.family: Style.font.family
                                font.pixelSize: 12
                                font.bold: parent.modelData === svc.activeProfile
                            }
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: svc.setProfile(parent.modelData)
                            }
                        }
                    }
                }

                Rectangle { Layout.fillWidth: true; height: 1; color: root.sepCol }

                // Quick Toggles
                GridLayout {
                    Layout.fillWidth: true
                    columns: 2
                    rowSpacing: 8
                    columnSpacing: 8

                    Rectangle {
                        Layout.fillWidth: true
                        height: 32; radius: 6
                        color: svc.ecoMode ? root.accentCol : root.surfaceBg
                        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        Text {
                            anchors.centerIn: parent
                            text: svc.ecoMode ? "Eco: ON" : "Eco: OFF"
                            color: svc.ecoMode ? root.popupBg : root.popupFg
                            font.family: Style.font.family; font.pixelSize: 12
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: svc.toggleEco() }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 32; radius: 6
                        color: svc.micMuted ? root.urgentCol : root.surfaceBg
                        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        Text {
                            anchors.centerIn: parent
                            text: svc.micMuted ? "Mic Muted" : "Mic Live"
                            color: svc.micMuted ? root.popupBg : root.popupFg
                            font.family: Style.font.family; font.pixelSize: 12
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: svc.toggleMicMute() }
                    }

                    Rectangle {
                        Layout.fillWidth: true
                        height: 32; radius: 6
                        color: svc.passthroughMode ? root.urgentCol : root.surfaceBg
                        Behavior on color { ColorAnimation { duration: 120; easing.type: Easing.OutCubic } }
                        Text {
                            anchors.centerIn: parent
                            text: svc.passthroughMode ? "Passthrough: ON" : "Passthrough"
                            color: svc.passthroughMode ? root.popupBg : root.popupFg
                            font.family: Style.font.family; font.pixelSize: 12
                        }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: svc.togglePassthrough() }
                    }

                    Rectangle {
                        readonly property bool canBuzz: svc.connected && !svc.ecoMode && !svc.passthroughMode
                        Layout.fillWidth: true
                        height: 32; radius: 6
                        color: root.surfaceBg
                        opacity: canBuzz ? 1.0 : 0.45
                        Text {
                            anchors.centerIn: parent
                            text: "Buzz"
                            color: root.popupFg
                            font.family: Style.font.family; font.pixelSize: 12
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: parent.canBuzz
                            cursorShape: parent.canBuzz ? Qt.PointingHandCursor : Qt.ArrowCursor
                            onClicked: svc.testRumble()
                        }
                    }
                }

                // Footer: FW versions + Open Settings
                RowLayout {
                    Layout.fillWidth: true
                    Text {
                        visible: svc.controllerFirmware.length > 0
                        text: "FW " + svc.controllerFirmware + (svc.dongleFirmware ? (" / " + svc.dongleFirmware) : "")
                        color: root.quietFg
                        font.family: Style.font.family
                        font.pixelSize: 10
                    }
                    Item { Layout.fillWidth: true }
                    Rectangle {
                        height: 28; width: openLbl.implicitWidth + 18; radius: 6
                        color: root.accentCol
                        Text {
                            id: openLbl
                            anchors.centerIn: parent
                            text: "Open Grip"
                            color: root.popupBg
                            font.family: Style.font.family; font.pixelSize: 12; font.bold: true
                        }
                        MouseArea {
                            anchors.fill: parent
                            cursorShape: Qt.PointingHandCursor
                            onClicked: {
                                root.close()
                                svc.openApp()
                            }
                        }
                    }
                }
            }
        }
    }
}
