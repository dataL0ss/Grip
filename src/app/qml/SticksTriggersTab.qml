import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    function updateStick(which, mutator) {
        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
        if (!copy[which]) copy[which] = {}
        mutator(copy[which])
        Backend.saveProfileMap(copy)
    }

    function updateTrigger(which, mutator) {
        var copy = JSON.parse(JSON.stringify(Backend.profileData || {}))
        if (!copy[which]) copy[which] = {}
        mutator(copy[which])
        Backend.saveProfileMap(copy)
    }

    ColumnLayout {
        width: root.availableWidth - 40
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 16

        Item { height: 6 }

        // Header + HE Calibration bar
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 2
                Text { text: "Hall Effect Sticks & Triggers"; color: Theme.foreground; font.pixelSize: 22; font.bold: true }
                Text { text: "Tune inner/outer deadzones, draggable 6-point response curves, hair-triggers, and Hall Effect calibration"; color: Theme.muted; font.pixelSize: 12 }
            }
            Item { Layout.fillWidth: true }

            Button {
                text: "Guided Calibration Wizard"
                onClicked: calWizard.begin()
                background: Rectangle { radius: 6; color: Theme.accent }
                contentItem: Text { text: parent.text; color: Theme.background; font.pixelSize: 12; font.bold: true; leftPadding: 14; rightPadding: 14; verticalAlignment: Text.AlignVCenter }
            }
            Button {
                text: "Reset Cal"
                onClicked: Backend.resetCalibration()
                background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                contentItem: Text { text: parent.text; color: Theme.foreground; font.pixelSize: 12; leftPadding: 10; rightPadding: 10; verticalAlignment: Text.AlignVCenter }
            }
        }

        CalibrationWizard { id: calWizard }

        // Left & Right Stick Cards side by side
        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            Repeater {
                model: [
                    { key: "left_stick", title: "Left Hall Effect Stick" },
                    { key: "right_stick", title: "Right Hall Effect Stick" }
                ]
                delegate: Rectangle {
                    id: stickCard
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: sCol.implicitHeight + 28
                    radius: 10
                    color: Theme.surface
                    border.color: Theme.border

                    property var cfg: (Backend.profileData && Backend.profileData[stickCard.modelData.key]) || ({})

                    ColumnLayout {
                        id: sCol
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 10

                        Text { text: stickCard.modelData.title; color: Theme.foreground; font.pixelSize: 15; font.bold: true }

                        RowLayout {
                            Layout.fillWidth: true
                            spacing: 6
                            Repeater {
                                model: ["linear", "dynamic", "precision", "aggressive"]
                                delegate: Button {
                                    id: presetBtn
                                    required property string modelData
                                    text: presetBtn.modelData
                                    onClicked: {
                                        var pts = Backend.curvePresetPoints(presetBtn.modelData)
                                        root.updateStick(stickCard.modelData.key, function(s) {
                                            s.preset = presetBtn.modelData
                                            s.curve = pts
                                        })
                                    }
                                    background: Rectangle { radius: 5; color: (stickCard.cfg.preset === presetBtn.modelData) ? Theme.accent : Theme.surfaceAlt }
                                    contentItem: Text { text: parent.text; color: (stickCard.cfg.preset === presetBtn.modelData) ? Theme.background : Theme.foreground; font.pixelSize: 11; leftPadding: 8; rightPadding: 8; verticalAlignment: Text.AlignVCenter }
                                }
                            }
                        }

                        CurveEditor {
                            Layout.fillWidth: true
                            Layout.preferredHeight: 190
                            points: stickCard.cfg.curve || Backend.curvePresetPoints("linear")
                            onCurveEdited: function(newPts) {
                                root.updateStick(stickCard.modelData.key, function(s) {
                                    s.preset = "custom"
                                    s.curve = newPts
                                })
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Inner DZ"; color: Theme.muted; font.pixelSize: 12; Layout.preferredWidth: 70 }
                            Slider {
                                Layout.fillWidth: true
                                from: 0.0; to: 0.30; stepSize: 0.01
                                value: stickCard.cfg.inner_deadzone !== undefined ? stickCard.cfg.inner_deadzone : 0.04
                                onMoved: root.updateStick(stickCard.modelData.key, function(s) { s.inner_deadzone = Math.round(value * 100) / 100 })
                            }
                            Text { text: Math.round((stickCard.cfg.inner_deadzone || 0) * 100) + "%"; color: Theme.foreground; font.pixelSize: 12; Layout.preferredWidth: 36 }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Outer DZ"; color: Theme.muted; font.pixelSize: 12; Layout.preferredWidth: 70 }
                            Slider {
                                Layout.fillWidth: true
                                from: 0.0; to: 0.25; stepSize: 0.01
                                value: stickCard.cfg.outer_deadzone !== undefined ? stickCard.cfg.outer_deadzone : 0.02
                                onMoved: root.updateStick(stickCard.modelData.key, function(s) { s.outer_deadzone = Math.round(value * 100) / 100 })
                            }
                            Text { text: Math.round((stickCard.cfg.outer_deadzone || 0) * 100) + "%"; color: Theme.foreground; font.pixelSize: 12; Layout.preferredWidth: 36 }
                        }

                        RowLayout {
                            spacing: 14
                            CheckBox {
                                text: "Axial Deadzone"
                                checked: stickCard.cfg.mode === "axial"
                                onToggled: root.updateStick(stickCard.modelData.key, function(s) { s.mode = checked ? "axial" : "radial" })
                                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                            }
                            CheckBox {
                                text: "Invert Y"
                                checked: !!stickCard.cfg.invert_y
                                onToggled: root.updateStick(stickCard.modelData.key, function(s) { s.invert_y = checked })
                                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                            }
                        }
                    }
                }
            }
        }

        // Triggers Card
        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            Repeater {
                model: [
                    { key: "left_trigger", title: "Left Trigger (LT)" },
                    { key: "right_trigger", title: "Right Trigger (RT)" }
                ]
                delegate: Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: tCol.implicitHeight + 28
                    radius: 10
                    color: Theme.surface
                    border.color: Theme.border

                    property var tcfg: (Backend.profileData && Backend.profileData[modelData.key]) || ({})

                    ColumnLayout {
                        id: tCol
                        anchors.fill: parent
                        anchors.margins: 14
                        spacing: 8

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: modelData.title; color: Theme.foreground; font.pixelSize: 14; font.bold: true }
                            Item { Layout.fillWidth: true }
                            CheckBox {
                                text: "Hair-Trigger Digital Snap"
                                checked: !!tcfg.hair_trigger
                                onToggled: root.updateTrigger(modelData.key, function(t) { t.hair_trigger = checked })
                                contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                            }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            Text { text: "Inner DZ"; color: Theme.muted; font.pixelSize: 12; Layout.preferredWidth: 78 }
                            Slider {
                                Layout.fillWidth: true
                                from: 0.0; to: 0.30; stepSize: 0.01
                                value: tcfg.inner_deadzone !== undefined ? tcfg.inner_deadzone : 0.02
                                onMoved: root.updateTrigger(modelData.key, function(t) { t.inner_deadzone = Math.round(value * 100) / 100 })
                            }
                            Text { text: Math.round((tcfg.inner_deadzone || 0) * 100) + "%"; color: Theme.foreground; font.pixelSize: 12; Layout.preferredWidth: 36 }
                        }

                        RowLayout {
                            Layout.fillWidth: true
                            visible: !!tcfg.hair_trigger
                            Text { text: "Actuation"; color: Theme.muted; font.pixelSize: 12; Layout.preferredWidth: 78 }
                            Slider {
                                Layout.fillWidth: true
                                from: 0.03; to: 0.60; stepSize: 0.01
                                value: tcfg.hair_threshold !== undefined ? tcfg.hair_threshold : 0.08
                                onMoved: root.updateTrigger(modelData.key, function(t) { t.hair_threshold = Math.round(value * 100) / 100 })
                            }
                            Text { text: Math.round((tcfg.hair_threshold || 0.08) * 100) + "%"; color: Theme.accent; font.pixelSize: 12; Layout.preferredWidth: 36 }
                        }
                    }
                }
            }
        }

        Item { height: 12 }
    }
}
