import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    function listToCsv(arr) {
        return arr ? arr.join(", ") : ""
    }

    function csvToList(text) {
        var parts = text.split(",")
        var out = []
        for (var i = 0; i < parts.length; i++) {
            var s = parts[i].trim()
            if (s.length > 0) out.push(s)
        }
        return out
    }

    ColumnLayout {
        width: root.availableWidth - 40
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Item { height: 6 }

        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 2
                Text { text: "Profiles & Hyprland Auto-Switch"; color: Theme.foreground; font.pixelSize: 22; font.bold: true }
                Text { text: "Automatically switch bindings, curves, rumble, and RGB per Steam game or Hyprland window class"; color: Theme.muted; font.pixelSize: 12 }
            }
            Item { Layout.fillWidth: true }
            CheckBox {
                text: "Auto-Switch on Window Focus"
                checked: Backend.autoSwitch
                onToggled: Backend.setAutoSwitch(checked)
                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
            }
            CheckBox {
                text: "Hardware Passthrough"
                checked: Backend.passthroughMode
                onToggled: Backend.setPassthroughMode(checked)
                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
            }
        }

        // Create / Manage Profiles Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: profCol.implicitHeight + 28
            radius: 10
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                id: profCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 12

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 10
                    TextField {
                        id: newProfName
                        Layout.fillWidth: true
                        placeholderText: "New profile name (e.g. FPS, Elden Ring, Racing)..."
                        color: Theme.foreground
                        placeholderTextColor: Theme.muted
                        font.pixelSize: 13
                        background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: parent.activeFocus ? Theme.accent : Theme.border }
                    }
                    Button {
                        text: "Create from Current"
                        onClicked: {
                            if (Backend.createProfile(newProfName.text)) {
                                newProfName.text = ""
                            }
                        }
                        background: Rectangle { radius: 6; color: Theme.accent }
                        contentItem: Text { text: parent.text; color: Theme.background; font.pixelSize: 12; font.bold: true; leftPadding: 14; rightPadding: 14; verticalAlignment: Text.AlignVCenter }
                    }
                }

                Flow {
                    Layout.fillWidth: true
                    spacing: 8
                    Repeater {
                        model: Backend.profiles
                        delegate: Rectangle {
                            height: 36
                            width: chipRow.implicitWidth + 20
                            radius: 7
                            color: (modelData === Backend.activeProfile) ? Theme.accent : Theme.surfaceAlt
                            border.color: Theme.border

                            RowLayout {
                                id: chipRow
                                anchors.centerIn: parent
                                spacing: 8
                                Text {
                                    text: modelData
                                    color: (modelData === Backend.activeProfile) ? Theme.background : Theme.foreground
                                    font.pixelSize: 13
                                    font.bold: modelData === Backend.activeProfile
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: Backend.setActiveProfile(modelData)
                                    }
                                }
                                Text {
                                    visible: modelData !== "Default"
                                    text: "✕"
                                    color: (modelData === Backend.activeProfile) ? Theme.background : Theme.danger
                                    font.pixelSize: 11
                                    MouseArea {
                                        anchors.fill: parent
                                        cursorShape: Qt.PointingHandCursor
                                        onClicked: Backend.deleteProfile(modelData)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Auto-switch Rules for Active Profile
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: matchCol.implicitHeight + 28
            radius: 10
            color: Theme.surface
            border.color: Theme.border

            ColumnLayout {
                id: matchCol
                anchors.fill: parent
                anchors.margins: 14
                spacing: 10

                Text {
                    text: "AUTO-SWITCH RULES FOR \"" + Backend.activeProfile + "\""
                    color: Theme.muted; font.pixelSize: 11; font.bold: true
                }

                Text { text: "Window Classes / Steam AppIDs (comma-separated, e.g. steam_app_1172470, cs2)"; color: Theme.foreground; font.pixelSize: 12 }
                TextField {
                    Layout.fillWidth: true
                    text: root.listToCsv(Backend.profileData.match_classes)
                    color: Theme.foreground
                    font.pixelSize: 12
                    onEditingFinished: {
                        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
                        copy.match_classes = root.csvToList(text)
                        Backend.saveProfileMap(copy)
                    }
                    background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: parent.activeFocus ? Theme.accent : Theme.border }
                }

                Text { text: "Window Title Substrings (comma-separated, optional)"; color: Theme.foreground; font.pixelSize: 12 }
                TextField {
                    Layout.fillWidth: true
                    text: root.listToCsv(Backend.profileData.match_titles)
                    color: Theme.foreground
                    font.pixelSize: 12
                    onEditingFinished: {
                        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
                        copy.match_titles = root.csvToList(text)
                        Backend.saveProfileMap(copy)
                    }
                    background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: parent.activeFocus ? Theme.accent : Theme.border }
                }
            }
        }

        Item { height: 12 }
    }
}
