import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

ScrollView {
    id: root
    clip: true
    contentWidth: availableWidth

    // Rolling Hall Effect circularity benchmark (36 angular sectors, 10 deg each)
    property var leftMaxBySector: ({})
    property var rightMaxBySector: ({})
    property real leftCircErr: -1
    property real rightCircErr: -1

    function recordCircularity(isRight, x, y) {
        var r = Math.hypot(x, y)
        if (r < 0.70) return
        var ang = Math.atan2(y, x)
        if (ang < 0) ang += Math.PI * 2
        var sector = Math.floor((ang / (Math.PI * 2)) * 36) % 36
        var map = isRight ? rightMaxBySector : leftMaxBySector
        if (map[sector] === undefined || r > map[sector]) {
            map[sector] = r
            var keys = Object.keys(map)
            if (keys.length >= 18) {
                var sum = 0
                for (var i = 0; i < keys.length; i++) {
                    sum += Math.abs(map[keys[i]] - 1.0)
                }
                var avgErr = (sum / keys.length) * 100.0
                if (isRight) rightCircErr = avgErr
                else leftCircErr = avgErr
            }
        }
    }

    function resetCircularity() {
        leftMaxBySector = ({})
        rightMaxBySector = ({})
        leftCircErr = -1
        rightCircErr = -1
    }

    Connections {
        target: Backend
        function onLiveFrameChanged() {
            root.recordCircularity(false, Backend.outLx, Backend.outLy)
            root.recordCircularity(true, Backend.outRx, Backend.outRy)
        }
    }

    ColumnLayout {
        width: root.availableWidth - 40
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 14

        Item { height: 6 }

        Rectangle {
            visible: Backend.isWindows
            Layout.fillWidth: true
            implicitHeight: winCol.implicitHeight + 20
            radius: 10
            color: Theme.surface
            border.color: Theme.border
            ColumnLayout {
                id: winCol
                anchors.fill: parent
                anchors.margins: 12
                spacing: 6
                Text {
                    text: "Windows drivers"
                    color: Theme.foreground
                    font.pixelSize: 14
                    font.bold: true
                }
                Text {
                    text: Backend.vigemReady
                          ? "ViGEmBus is ready. Games see the virtual Xbox 360 pad."
                          : "ViGEmBus is not installed. Install the official Nefarius ViGEmBus driver, then restart Grip."
                    color: Backend.vigemReady ? Theme.success : Theme.warning
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.pixelSize: 12
                }
                Text {
                    text: Backend.hidhideActive
                          ? "HidHide is hiding the raw SCUF pad from other apps."
                          : "HidHide is not active. Games may also see the raw SCUF pad."
                    color: Backend.hidhideActive ? Theme.success : Theme.muted
                    wrapMode: Text.WordWrap
                    Layout.fillWidth: true
                    font.pixelSize: 12
                }
                CheckBox {
                    text: "Start with Windows"
                    checked: Backend.startWithWindows
                    onToggled: Backend.setStartWithWindows(checked)
                    contentItem: Text { text: parent.text; color: Theme.foreground; leftPadding: 28; verticalAlignment: Text.AlignVCenter; font.pixelSize: 12 }
                }
            }
        }

        // Compact Hardware Action Strip
        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Text {
                text: "LIVE OVERVIEW"
                color: Theme.muted
                font.pixelSize: 11
                font.bold: true
                font.letterSpacing: 1.4
            }
            Item { Layout.fillWidth: true }

            // Live Polling Rate badge (tabular monospace)
            Rectangle {
                height: 30; width: 88; radius: 6
                color: Theme.surface
                border.color: Backend.pollHz > 0 ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.65) : Theme.border
                Behavior on border.color { ColorAnimation { duration: 150; easing.type: Easing.OutCubic } }
                Text {
                    anchors.centerIn: parent
                    text: Backend.pollHz > 0 ? (Backend.pollHz + " Hz") : "Idle"
                    color: Backend.pollHz > 0 ? Theme.accent : Theme.muted
                    font.family: "monospace"
                    font.pixelSize: 12; font.bold: true
                }
            }

            GripButton {
                text: "Buzz"
                enabled: Backend.connected && !Backend.ecoMode && !Backend.passthroughMode
                tooltipText: !Backend.connected ? "Controller disconnected"
                           : (Backend.ecoMode ? "Rumble disabled while Eco Mode is ON"
                           : (Backend.passthroughMode ? "Disabled in Hardware Passthrough" : "Send 280ms dual-motor rumble pulse"))
                onClicked: Backend.testRumble(180, 140, 280)
            }
            GripButton {
                text: Backend.micMuted ? "Mic: Muted" : "Mic: Live"
                variant: "danger"
                active: Backend.micMuted
                onClicked: Backend.toggleMicMute()
            }
            GripButton {
                text: Backend.passthroughMode ? "Passthrough: ON" : "Passthrough"
                variant: "warning"
                active: Backend.passthroughMode
                tooltipText: "Release controller to raw hardware mode"
                onClicked: Backend.setPassthroughMode(!Backend.passthroughMode)
            }
            GripButton {
                text: Backend.ecoMode ? "Eco: ON" : "Eco: OFF"
                variant: "warning"
                active: Backend.ecoMode
                tooltipText: "Eco Mode saves battery by disabling rumble motors"
                onClicked: Backend.setEcoMode(!Backend.ecoMode)
            }
        }

        // Hero Interactive SCUF Envision Pro V2 Studio Stage
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 468
            radius: 14
            border.color: Theme.border
            gradient: Gradient {
                GradientStop { position: 0.0; color: Qt.darker(Theme.surface, 1.18) }
                GradientStop { position: 1.0; color: Theme.surface }
            }

            ControllerVisual {
                anchors.fill: parent
                anchors.margins: 10
                interactive: false
                showBadges: true
                bindingMap: Backend.shiftActive
                            ? (Backend.profileData.shift_bindings || ({}))
                            : (Backend.profileData.bindings || ({}))
            }

            // Live Layer & Active Press Pill at bottom-left
            RowLayout {
                anchors.left: parent.left
                anchors.bottom: parent.bottom
                anchors.margins: 14
                spacing: 8

                Rectangle {
                    height: 24; width: 88; radius: 5
                    color: Backend.shiftActive ? Theme.accent : Theme.surfaceAlt
                    Text {
                        anchors.centerIn: parent
                        text: Backend.shiftActive ? "SHIFT ON" : "Base Layer"
                        color: Backend.shiftActive ? Theme.background : Theme.muted
                        font.pixelSize: 10; font.bold: Backend.shiftActive
                    }
                }
                Rectangle {
                    height: 24; width: 96; radius: 5
                    color: Backend.sniperActive ? Theme.warning : Theme.surfaceAlt
                    Text {
                        anchors.centerIn: parent
                        text: Backend.sniperActive ? "SNIPER ON" : "Sniper: Off"
                        color: Backend.sniperActive ? Theme.background : Theme.muted
                        font.pixelSize: 10; font.bold: Backend.sniperActive
                    }
                }
            }

            // Active pressed keys ticker at bottom-right
            Text {
                anchors.right: parent.right
                anchors.bottom: parent.bottom
                anchors.margins: 16
                text: Backend.pressedButtons.length > 0
                      ? ("Active: " + Backend.pressedButtons.join(" + "))
                      : "All controls centered"
                color: Backend.pressedButtons.length > 0 ? Theme.success : Theme.muted
                font.pixelSize: 11
                font.bold: Backend.pressedButtons.length > 0
            }
        }

        // Dual Precision Hall Effect Stick Telemetry + Circularity Benchmark Card
        Rectangle {
            Layout.fillWidth: true
            implicitHeight: telRow.implicitHeight + 28
            radius: 12
            color: Theme.surface
            border.color: Theme.border

            RowLayout {
                id: telRow
                anchors.fill: parent
                anchors.margins: 14
                spacing: 22

                StickPlot {
                    label: "Left Stick"
                    rawX: Backend.rawLx
                    rawY: Backend.rawLy
                    outX: Backend.outLx
                    outY: Backend.outLy
                    deadzone: Backend.profileData.left_stick ? Backend.profileData.left_stick.inner_deadzone : 0.04
                }

                StickPlot {
                    label: "Right Stick"
                    rawX: Backend.rawRx
                    rawY: Backend.rawRy
                    outX: Backend.outRx
                    outY: Backend.outRy
                    deadzone: Backend.profileData.right_stick ? Backend.profileData.right_stick.inner_deadzone : 0.04
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "HALL EFFECT TELEMETRY"; color: Theme.muted; font.pixelSize: 11; font.bold: true }
                        Item { Layout.fillWidth: true }
                        GripButton {
                            text: "Reset Sweep"
                            buttonHeight: 26
                            pixelSize: 11
                            padX: 10
                            onClicked: root.resetCircularity()
                        }
                    }

                    Text {
                        text: "Rotate sticks 360° along the outer rim to measure Hall Effect circularity error."
                        color: Theme.muted
                        font.pixelSize: 11
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 10
                        Rectangle {
                            Layout.fillWidth: true; height: 54; radius: 8; color: Theme.surfaceAlt
                            Column {
                                anchors.centerIn: parent; spacing: 2
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Left Circularity Error"; color: Theme.muted; font.pixelSize: 10 }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: root.leftCircErr >= 0 ? (root.leftCircErr.toFixed(1) + "%") : "Sweep stick…"
                                    color: root.leftCircErr >= 0 ? (root.leftCircErr < 8 ? Theme.success : Theme.warning) : Theme.muted
                                    font.family: "monospace"
                                    font.pixelSize: 15; font.bold: true
                                }
                            }
                        }
                        Rectangle {
                            Layout.fillWidth: true; height: 54; radius: 8; color: Theme.surfaceAlt
                            Column {
                                anchors.centerIn: parent; spacing: 2
                                Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Right Circularity Error"; color: Theme.muted; font.pixelSize: 10 }
                                Text {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    text: root.rightCircErr >= 0 ? (root.rightCircErr.toFixed(1) + "%") : "Sweep stick…"
                                    color: root.rightCircErr >= 0 ? (root.rightCircErr < 8 ? Theme.success : Theme.warning) : Theme.muted
                                    font.family: "monospace"
                                    font.pixelSize: 15; font.bold: true
                                }
                            }
                        }
                    }

                    Text {
                        text: "LS (" + Backend.rawLxInt + ", " + Backend.rawLyInt + ")  ·  RS ("
                              + Backend.rawRxInt + ", " + Backend.rawRyInt + ")  ·  LT/RT ("
                              + Backend.rawLtInt + " / " + Backend.rawRtInt + ")"
                        color: Theme.muted
                        font.family: "monospace"
                        font.pixelSize: 11
                    }
                }
            }
        }

        Item { height: 10 }
    }
}
