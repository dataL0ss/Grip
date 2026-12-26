import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ApplicationWindow {
    id: root
    width: 1200
    height: 780
    minimumWidth: 980
    minimumHeight: 660
    visible: !Backend.startMinimized
    title: "Grip — SCUF Envision Pro V2"
    color: Theme.background

    onClosing: function(close) {
        if (Backend.isWindows && !Backend.quitRequested) {
            close.accepted = false
            root.hide()
        }
    }

    Connections {
        target: Backend
        function onRaiseRequested() {
            root.show()
            root.raise()
            root.requestActivate()
        }
        function onQuitRequestedChanged() {
            if (Backend.quitRequested) Qt.quit()
        }
    }

    property int currentTab: 0
    readonly property var navItems: [
        { label: "OVERVIEW", sub: "Live Pad & Benchmarks", icon: "overview" },
        { label: "MAPPINGS", sub: "Paddles, SAX & Macros", icon: "mappings" },
        { label: "STICKS", sub: "Hall Curves & Calibrate", icon: "sticks" },
        { label: "LIGHTING", sub: "9-LED RGB, Rumble & Audio", icon: "lighting" },
        { label: "PROFILES", sub: "Hyprland Auto-Switch", icon: "profiles" }
    ]

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Sleek Hardware Suite Top HUD Bar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            color: Qt.darker(Theme.surface, 1.12)

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 14

                // Brand mark
                RowLayout {
                    spacing: 10
                    Rectangle {
                        width: 4; height: 24; radius: 2
                        color: Theme.accent
                    }
                    ColumnLayout {
                        spacing: -1
                        Text {
                            text: "GRIP"
                            color: Theme.foreground
                            font.pixelSize: 16
                            font.bold: true
                            font.letterSpacing: 2.2
                        }
                        Text {
                            text: "ENVISION PRO V2 · HALL EFFECT"
                            color: Theme.muted
                            font.pixelSize: 9
                            font.letterSpacing: 1.4
                        }
                    }
                }

                Rectangle { width: 1; height: 26; color: Theme.border }

                // Live Link Pill
                Rectangle {
                    height: 30; width: linkRow.implicitWidth + 20; radius: 15
                    color: Theme.surfaceAlt
                    border.width: 1
                    border.color: Backend.connected ? Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.55) : Theme.border

                    RowLayout {
                        id: linkRow
                        anchors.centerIn: parent
                        spacing: 7
                        Rectangle {
                            width: 8; height: 8; radius: 4
                            color: Backend.connected ? Theme.success
                                 : (Backend.transport === "dongle_idle" ? Theme.warning : Theme.danger)
                        }
                        Text {
                            text: Backend.connected
                                  ? (Backend.transport === "wireless" ? "SLIPSTREAM 2.4G" : "USB-C WIRED")
                                  : (Backend.transport === "dongle_idle" ? "DONGLE IDLE"
                                     : (Backend.daemonOnline ? "DISCONNECTED" : "DAEMON OFFLINE"))
                            color: Theme.foreground
                            font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.0
                        }
                    }
                }

                // Visual Battery Gauge
                RowLayout {
                    visible: Backend.connected && Backend.batteryPercent >= 0
                    spacing: 8
                    Rectangle {
                        width: 34; height: 15; radius: 3
                        color: "transparent"
                        border.width: 1.5
                        border.color: Backend.batteryPercent <= 20 ? Theme.danger : Theme.muted
                        Rectangle {
                            x: 2; y: 2
                            width: Math.max(2, (parent.width - 4) * (Backend.batteryPercent / 100.0))
                            height: parent.height - 4; radius: 1.5
                            color: Backend.batteryPercent <= 20 ? Theme.danger
                                 : (Backend.chargeState === "charging" ? Theme.accent : Theme.success)
                        }
                    }
                    RowLayout {
                        spacing: 4
                        Text {
                            text: Backend.batteryPercent + "%"
                            color: Theme.foreground
                            font.family: "monospace"
                            font.pixelSize: 12; font.bold: true
                        }
                        GripIcon {
                            visible: Backend.chargeState === "charging"
                            name: "bolt"
                            width: 12; height: 12
                            color: Theme.accent
                        }
                    }
                }

                // Firmware Pill
                Rectangle {
                    visible: Backend.controllerFirmware.length > 0
                    height: 26; width: fwTxt.implicitWidth + 16; radius: 6
                    color: "transparent"
                    border.color: Theme.border
                    Text {
                        id: fwTxt
                        anchors.centerIn: parent
                        text: "FW " + Backend.controllerFirmware + (Backend.dongleFirmware ? ("  ·  DONGLE " + Backend.dongleFirmware) : "")
                        color: Theme.muted
                        font.family: "monospace"
                        font.pixelSize: 10; font.letterSpacing: 0.4
                    }
                }

                Item { Layout.fillWidth: true }

                // Profile Selector in Top HUD
                Text {
                    text: "PROFILE"
                    color: Theme.muted
                    font.pixelSize: 9; font.bold: true; font.letterSpacing: 1.2
                }
                ComboBox {
                    Layout.preferredWidth: 165
                    Layout.preferredHeight: 32
                    model: Backend.profiles
                    currentIndex: Math.max(0, Backend.profiles.indexOf(Backend.activeProfile))
                    onActivated: function(idx) {
                        if (idx >= 0 && idx < Backend.profiles.length) {
                            Backend.setActiveProfile(Backend.profiles[idx])
                        }
                    }
                    background: Rectangle {
                        radius: 6
                        color: Theme.surfaceAlt
                        border.color: Theme.border
                    }
                    contentItem: Text {
                        leftPadding: 10
                        text: parent.displayText
                        color: Theme.foreground
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 12; font.bold: true
                    }
                }
            }

            Rectangle {
                anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
                height: 1; color: Theme.border
            }
        }

        // Body: Slim Gaming Nav Rail + Main Content
        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: 0

            Rectangle {
                Layout.fillHeight: true
                Layout.preferredWidth: 204
                color: Qt.darker(Theme.surface, 1.06)

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: 10
                    anchors.bottomMargin: 10
                    anchors.leftMargin: 10
                    anchors.rightMargin: 10
                    spacing: 5

                    Repeater {
                        model: root.navItems
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            property bool active: root.currentTab === index
                            Layout.fillWidth: true
                            height: 46
                            radius: 8
                            color: active ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.14)
                                 : (navHover.containsMouse ? Theme.surfaceAlt : "transparent")
                            border.width: active ? 1 : 0
                            border.color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.45)

                            Behavior on color {
                                ColorAnimation { duration: 130; easing.type: Easing.OutCubic }
                            }

                            // Sharp gaming left accent indicator bar
                            Rectangle {
                                width: 3
                                height: parent.active ? 26 : 0
                                radius: 1.5
                                anchors.left: parent.left; anchors.leftMargin: 3
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.accent
                                opacity: parent.active ? 1.0 : 0.0

                                Behavior on height {
                                    NumberAnimation { duration: 150; easing.type: Easing.OutCubic }
                                }
                                Behavior on opacity {
                                    NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
                                }
                            }

                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 14
                                anchors.rightMargin: 10
                                spacing: 11
                                GripIcon {
                                    name: modelData.icon
                                    width: 15; height: 15
                                    color: parent.parent.active ? Theme.accent : Theme.muted
                                }
                                ColumnLayout {
                                    spacing: 1
                                    Text {
                                        text: modelData.label
                                        color: parent.parent.parent.active ? Theme.foreground : Theme.muted
                                        font.pixelSize: 11; font.bold: true; font.letterSpacing: 1.1
                                    }
                                    Text {
                                        text: modelData.sub
                                        color: Theme.muted
                                        font.pixelSize: 10
                                        opacity: 0.78
                                    }
                                }
                            }

                            MouseArea {
                                id: navHover
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: root.currentTab = index
                            }
                        }
                    }

                    Item { Layout.fillHeight: true }

                    // Subtle Bragi engine status footer
                    Rectangle {
                        Layout.fillWidth: true
                        height: 36; radius: 7
                        color: Theme.surfaceAlt
                        border.color: Theme.border
                        RowLayout {
                            anchors.fill: parent; anchors.leftMargin: 10; anchors.rightMargin: 10
                            Rectangle {
                                width: 6; height: 6; radius: 3
                                color: Backend.softwareMode ? Theme.success : Theme.warning
                            }
                            Text {
                                text: Backend.softwareMode ? "BRAGI SW MODE" : "HARDWARE MODE"
                                color: Theme.muted
                                font.pixelSize: 9; font.bold: true; font.letterSpacing: 1.0
                            }
                        }
                    }
                }
            }

            Rectangle { Layout.fillHeight: true; width: 1; color: Theme.border }

            StackLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: root.currentTab

                DashboardTab {}
                MappingsTab {}
                SticksTriggersTab {}
                LightingAudioTab {}
                ProfilesTab {}
            }
        }
    }
}
