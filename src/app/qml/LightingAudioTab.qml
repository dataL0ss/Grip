import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    readonly property var swatches: [
        "#7aa2f7", "#9ece6a", "#bb9af7", "#f7768e", "#e0af68", "#7dcfff", "#ff9e64", "#ffffff"
    ]

    function saveRumble(field, val) {
        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
        copy[field] = Math.round(val * 100) / 100
        Backend.saveProfileMap(copy)
    }

    ColumnLayout {
        width: root.availableWidth - 40
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Item { height: 6 }

        ColumnLayout {
            spacing: 2
            Text { text: "Lighting, Haptics & 3.5mm Audio"; color: Theme.foreground; font.pixelSize: 22; font.bold: true }
            Text { text: "RGB lightbar, power/eco controls, independent rumble motors, and wireless 3.5mm headset sidetone"; color: Theme.muted; font.pixelSize: 12 }
        }

        // RGB & Power Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: rgbCol.implicitHeight + 28
            radius: 10
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                id: rgbCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "9-LED RGB LIGHTBAR & EFFECTS"; color: Theme.muted; font.pixelSize: 11; font.bold: true }
                    Item { Layout.fillWidth: true }
                    Text { text: "Effect: " + Backend.rgbEffect; color: Theme.accent; font.pixelSize: 11; font.bold: true }
                }

                // 9-LED Effect Mode Picker
                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: [
                            { id: "theme", label: "Omarchy Theme" },
                            { id: "static", label: "Static Solid" },
                            { id: "breathing", label: "Breathing Pulse" },
                            { id: "rainbow", label: "Rainbow Wave" },
                            { id: "battery", label: "9-LED Battery Bar" }
                        ]
                        delegate: Rectangle {
                            required property var modelData
                            property bool active: Backend.rgbEffect === modelData.id
                            height: 30; width: effLbl.implicitWidth + 20; radius: 6
                            color: active ? Theme.accent : Theme.surfaceAlt
                            border.color: active ? Theme.accent : Theme.border
                            Text {
                                id: effLbl; anchors.centerIn: parent
                                text: modelData.label
                                color: active ? Theme.background : Theme.foreground
                                font.pixelSize: 12; font.bold: active
                            }
                            MouseArea {
                                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                                onClicked: Backend.setRgbEffect(modelData.id, Backend.rgbColor, Backend.rgbBrightness, Backend.rgbSpeed)
                            }
                        }
                    }
                }

                RowLayout {
                    visible: Backend.rgbEffect === "static" || Backend.rgbEffect === "breathing"
                    spacing: 10
                    Repeater {
                        model: root.swatches
                        delegate: Rectangle {
                            required property string modelData
                            width: 30; height: 30; radius: 15
                            color: modelData
                            border.width: Backend.rgbColor.toLowerCase() === modelData.toLowerCase() ? 3 : 1
                            border.color: Theme.foreground
                            MouseArea {
                                anchors.fill: parent
                                cursorShape: Qt.PointingHandCursor
                                onClicked: Backend.setRgbEffect(Backend.rgbEffect, modelData, Backend.rgbBrightness, Backend.rgbSpeed)
                            }
                        }
                    }

                    TextField {
                        text: Backend.rgbColor
                        Layout.preferredWidth: 110
                        color: Theme.foreground
                        font.pixelSize: 12
                        onEditingFinished: Backend.setRgbEffect(Backend.rgbEffect, text.trim(), Backend.rgbBrightness, Backend.rgbSpeed)
                        background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "Brightness"; color: Theme.foreground; font.pixelSize: 13; Layout.preferredWidth: 120 }
                    Slider {
                        Layout.fillWidth: true
                        from: 0; to: 100; stepSize: 5
                        value: Backend.rgbBrightness
                        onMoved: Backend.setRgbEffect(Backend.rgbEffect, Backend.rgbColor, Math.round(value), Backend.rgbSpeed)
                    }
                    Text { text: Backend.rgbBrightness + "%"; color: Theme.accent; font.pixelSize: 13; Layout.preferredWidth: 42 }
                }

                RowLayout {
                    Layout.fillWidth: true
                    visible: Backend.rgbEffect === "breathing" || Backend.rgbEffect === "rainbow"
                    Text { text: "Effect Speed"; color: Theme.foreground; font.pixelSize: 13; Layout.preferredWidth: 120 }
                    Slider {
                        Layout.fillWidth: true
                        from: 1; to: 10; stepSize: 1
                        value: Backend.rgbSpeed
                        onMoved: Backend.setRgbEffect(Backend.rgbEffect, Backend.rgbColor, Backend.rgbBrightness, Math.round(value))
                    }
                    Text { text: Backend.rgbSpeed + "/10"; color: Theme.accent; font.pixelSize: 13; Layout.preferredWidth: 42 }
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 20
                    CheckBox {
                        text: "Eco Mode (disables rumble motors to maximize battery)"
                        checked: Backend.ecoMode
                        onToggled: Backend.setEcoMode(checked)
                        contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                    }
                    Item { Layout.fillWidth: true }
                    Text { text: "Sleep Timer"; color: Theme.muted; font.pixelSize: 12 }
                    ComboBox {
                        property var opts: [0, 5, 10, 15, 30, 60]
                        model: ["Off", "5 min", "10 min", "15 min", "30 min", "60 min"]
                        currentIndex: Math.max(0, opts.indexOf(Backend.sleepMinutes))
                        onActivated: function(i) { Backend.setSleepMinutes(opts[i]) }
                        background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                        contentItem: Text { leftPadding: 10; text: parent.displayText; color: Theme.foreground; font.pixelSize: 12; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
        }

        // Rumble / Haptics Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: rumCol.implicitHeight + 28
            radius: 10
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                id: rumCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "HAPTICS & FORCE FEEDBACK"; color: Theme.muted; font.pixelSize: 11; font.bold: true }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: "Pulse Heavy"
                        onClicked: Backend.testRumble(220, 0, 300)
                        background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                        contentItem: Text { text: parent.text; color: Theme.foreground; font.pixelSize: 11; leftPadding: 10; rightPadding: 10; verticalAlignment: Text.AlignVCenter }
                    }
                    Button {
                        text: "Pulse Light"
                        onClicked: Backend.testRumble(0, 220, 300)
                        background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                        contentItem: Text { text: parent.text; color: Theme.foreground; font.pixelSize: 11; leftPadding: 10; rightPadding: 10; verticalAlignment: Text.AlignVCenter }
                    }
                }

                Repeater {
                    model: [
                        { key: "rumble_master", label: "Master Gain" },
                        { key: "rumble_heavy", label: "Heavy Motor (Left)" },
                        { key: "rumble_light", label: "Light Motor (Right)" }
                    ]
                    delegate: RowLayout {
                        Layout.fillWidth: true
                        property real cur: (Backend.profileData && Backend.profileData[modelData.key] !== undefined) ? Backend.profileData[modelData.key] : 1.0
                        Text { text: modelData.label; color: Theme.foreground; font.pixelSize: 13; Layout.preferredWidth: 150 }
                        Slider {
                            Layout.fillWidth: true
                            from: 0.0; to: 2.0; stepSize: 0.05
                            value: cur
                            onMoved: root.saveRumble(modelData.key, value)
                        }
                        Text { text: Math.round(cur * 100) + "%"; color: Theme.accent; font.pixelSize: 13; Layout.preferredWidth: 48 }
                    }
                }
            }
        }

        // 3.5mm Audio & Sidetone Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: audCol.implicitHeight + 28
            radius: 10
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                id: audCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                Text { text: "3.5MM HEADSET AUDIO & SIDETONE"; color: Theme.muted; font.pixelSize: 11; font.bold: true }
                Text {
                    text: "Grip automatically unlocks the SCUF USB ALSA headphone gain from Linux's 50% default (16/32) to full 0 dB headroom (32/32)."
                    color: Theme.muted
                    font.pixelSize: 12
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    Text { text: "Hardware Mic Sidetone"; color: Theme.foreground; font.pixelSize: 13; Layout.preferredWidth: 160 }
                    Slider {
                        Layout.fillWidth: true
                        from: 0; to: 13; stepSize: 1
                        value: Backend.sidetoneLevel
                        onMoved: Backend.setSidetone(Math.round(value))
                    }
                    Text { text: Backend.sidetoneLevel === 0 ? "Off" : (Backend.sidetoneLevel + "/13"); color: Theme.accent; font.pixelSize: 13; Layout.preferredWidth: 48 }
                }

                RowLayout {
                    spacing: 10
                    Button {
                        text: Backend.audioMuted ? "Unmute System Audio" : "Mute System Audio"
                        onClicked: Backend.toggleAudioMute()
                        background: Rectangle { radius: 6; color: Backend.audioMuted ? Theme.danger : Theme.surfaceAlt; border.color: Theme.border }
                        contentItem: Text { text: parent.text; color: Backend.audioMuted ? Theme.background : Theme.foreground; font.pixelSize: 12; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter }
                    }
                    Button {
                        text: Backend.micMuted ? "Unmute Microphone" : "Mute Microphone"
                        onClicked: Backend.toggleMicMute()
                        background: Rectangle { radius: 6; color: Backend.micMuted ? Theme.danger : Theme.surfaceAlt; border.color: Theme.border }
                        contentItem: Text { text: parent.text; color: Backend.micMuted ? Theme.background : Theme.foreground; font.pixelSize: 12; leftPadding: 12; rightPadding: 12; verticalAlignment: Text.AlignVCenter }
                    }
                }
            }
        }

        Item { height: 12 }
    }
}
