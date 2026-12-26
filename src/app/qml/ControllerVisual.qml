import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Item {
    id: root
    property bool backView: false
    property bool manageBackView: true
    property bool interactive: false
    property string selectedButton: ""
    property var bindingMap: ({})
    property bool showBadges: false
    signal buttonSelected(string key)
    signal backViewRequested(bool back)

    implicitWidth: 740
    implicitHeight: 450

    function isPressed(btn) {
        return Backend.pressedButtons.indexOf(btn) !== -1
    }

    function anyBackPressed() {
        return isPressed("P1") || isPressed("P2") || isPressed("P3") || isPressed("P4")
    }

    function badgeFor(btn) {
        if (!showBadges || !bindingMap) return ""
        var b = bindingMap[btn]
        if (!b || !b.kind || b.kind === "none") return ""
        if (b.kind === "gamepad") return b.target || ""
        if (b.kind === "keyboard") return (b.target || "").replace(/KEY_/g, "")
        if (b.kind === "macro") return "MACRO"
        if (b.kind === "shift") return "SHIFT"
        if (b.kind === "sniper") return "SNIPER"
        if (b.kind === "profile_cycle") return "PROF"
        if (b.kind === "audio_mute") return "MUTE"
        if (b.kind === "mic_mute") return "MIC"
        if (b.kind === "volume_up") return "VOL+"
        if (b.kind === "volume_down") return "VOL-"
        return ""
    }

    function selectBtn(btn) {
        if (!interactive) return
        buttonSelected(btn)
    }

    // Subtle studio spotlight backdrop behind the controller render
    Canvas {
        anchors.fill: parent
        property color glowCol: Backend.connected ? Backend.rgbColor : Theme.accent
        onGlowColChanged: requestPaint()
        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var cx = width * 0.5
            var cy = height * 0.52
            var r = Math.min(width, height) * 0.58
            var g = ctx.createRadialGradient(cx, cy, r * 0.06, cx, cy, r)
            g.addColorStop(0.0, Qt.rgba(glowCol.r, glowCol.g, glowCol.b, 0.16))
            g.addColorStop(0.55, Qt.rgba(glowCol.r, glowCol.g, glowCol.b, 0.04))
            g.addColorStop(1.0, "transparent")
            ctx.fillStyle = g
            ctx.fillRect(0, 0, width, height)
        }
    }

    // Sleek segmented Front / Back view toggle
    Rectangle {
        id: viewSwitch
        anchors.top: parent.top
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.topMargin: 4
        height: 30
        width: 256
        radius: 15
        color: Qt.darker(Theme.surface, 1.25)
        border.color: Theme.border
        z: 20

        RowLayout {
            anchors.fill: parent
            anchors.margins: 3
            spacing: 3

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 12
                color: !root.backView ? Theme.accent : "transparent"
                Text {
                    anchors.centerIn: parent
                    text: "FRONT"
                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.2
                    color: !root.backView ? Theme.background : Theme.muted
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.manageBackView) root.backView = false
                        root.backViewRequested(false)
                    }
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                radius: 12
                color: root.backView ? Theme.accent
                     : (root.anyBackPressed() ? Qt.rgba(Theme.success.r, Theme.success.g, Theme.success.b, 0.85) : "transparent")
                Text {
                    anchors.centerIn: parent
                    text: "BACK · PADDLES"
                    font.pixelSize: 10; font.bold: true; font.letterSpacing: 1.0
                    color: (root.backView || root.anyBackPressed()) ? Theme.background : Theme.muted
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                    onClicked: {
                        if (root.manageBackView) root.backView = true
                        root.backViewRequested(true)
                    }
                }
            }
        }
    }

    // Aspect-locked 16:10 (1280x800) photo stage so normalized coordinates match the render pixel-for-pixel
    Item {
        id: photoStage
        readonly property real availW: root.width - 16
        readonly property real availH: root.height - 42
        readonly property real ratio: 1280.0 / 800.0
        width: Math.min(availW, availH * ratio)
        height: width / ratio
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.verticalCenter: parent.verticalCenter
        anchors.verticalCenterOffset: 16

        Image {
            id: controllerImg
            anchors.fill: parent
            source: root.backView
                    ? "qrc:/qt/qml/Grip/src/app/assets/scuf_back.png"
                    : "qrc:/qt/qml/Grip/src/app/assets/scuf_front.png"
            fillMode: Image.PreserveAspectFit
            smooth: true
            mipmap: true
            asynchronous: false
        }

        // Translucent glowing hardware hotspot overlay (invisible when idle so the studio photo shines)
        component GlowHotspot: Item {
            property string keyName: ""
            property real cx: 0.5
            property real cy: 0.5
            property real wFrac: 0.05
            property real hFrac: 0.05
            property bool circular: true
            property real angle: 0
            property color accentTint: Theme.accent
            property bool showIdleHint: false
            property string hintLabel: ""
            property bool compactBadge: false

            readonly property bool pressedNow: root.isPressed(keyName)
            readonly property bool isSelected: root.interactive && root.selectedButton === keyName
            readonly property bool hovered: hitArea.containsMouse && root.interactive
            readonly property string badge: root.badgeFor(keyName)

            width: photoStage.width * wFrac
            height: circular ? width : (photoStage.height * hFrac)
            x: photoStage.width * cx - width / 2
            y: photoStage.height * cy - height / 2
            rotation: angle

            // Outer bloom ring when pressed or selected
            Rectangle {
                visible: pressedNow || isSelected
                anchors.centerIn: parent
                width: parent.width + 12
                height: parent.height + 12
                radius: circular ? width / 2 : 10
                color: Qt.rgba(accentTint.r, accentTint.g, accentTint.b, pressedNow ? 0.34 : 0.16)
            }

            // Crisp active / hover lens directly over physical button
            Rectangle {
                anchors.fill: parent
                radius: circular ? width / 2 : 6
                color: pressedNow ? Qt.rgba(accentTint.r, accentTint.g, accentTint.b, 0.58)
                     : (isSelected ? Qt.rgba(accentTint.r, accentTint.g, accentTint.b, 0.24)
                     : (hovered ? Qt.rgba(1, 1, 1, 0.16)
                     : (showIdleHint ? Qt.rgba(accentTint.r, accentTint.g, accentTint.b, 0.08) : "transparent")))
                border.width: pressedNow ? 2.4 : (isSelected ? 2.0 : (hovered || showIdleHint ? 1.2 : 0))
                border.color: pressedNow ? Qt.lighter(accentTint, 1.35)
                            : (isSelected ? accentTint
                            : (hovered ? Qt.rgba(1, 1, 1, 0.65)
                            : Qt.rgba(accentTint.r, accentTint.g, accentTint.b, 0.35)))
            }

            // Crisp floating label on paddles / extra keys or when pressed/selected
            Rectangle {
                visible: (badge.length > 0 && root.showBadges) || (hintLabel.length > 0 && (isSelected || pressedNow || root.interactive))
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                rotation: -angle
                height: compactBadge ? 16 : 18
                width: tagTxt.implicitWidth + (compactBadge ? 6 : 10)
                radius: 4
                color: pressedNow ? accentTint : Qt.rgba(0.06, 0.08, 0.12, 0.88)
                border.width: 1
                border.color: pressedNow ? Qt.lighter(accentTint, 1.3) : (isSelected ? accentTint : Theme.border)
                Text {
                    id: tagTxt
                    anchors.centerIn: parent
                    text: badge.length > 0 ? ((!compactBadge && hintLabel.length > 0) ? (hintLabel + "·" + badge) : badge) : hintLabel
                    color: pressedNow ? Theme.background : (badge.length > 0 ? Theme.success : Theme.foreground)
                    font.pixelSize: compactBadge ? 8 : 9
                    font.bold: true
                }
            }

            MouseArea {
                id: hitArea
                anchors.fill: parent
                hoverEnabled: root.interactive
                cursorShape: root.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
                onClicked: root.selectBtn(parent.keyName)
            }
        }

        // ============== FRONT VIEW OVERLAYS ==============
        Item {
            anchors.fill: parent
            visible: !root.backView

            // Live glowing RGB lightbar bloom right over the physical chin LED strip
            Rectangle {
                x: photoStage.width * 0.388
                y: photoStage.height * 0.682
                width: photoStage.width * 0.224
                height: Math.max(4, photoStage.height * 0.011)
                radius: height / 2
                color: Backend.rgbColor
                opacity: Backend.rgbBrightness / 100.0
            }
            Rectangle {
                x: photoStage.width * 0.375
                y: photoStage.height * 0.674
                width: photoStage.width * 0.250
                height: Math.max(12, photoStage.height * 0.028)
                radius: height / 2
                color: Backend.rgbColor
                opacity: (Backend.rgbBrightness / 100.0) * 0.28
            }

            // Top Trigger Analog Pressure HUD Bars above LB / RB
            Rectangle {
                x: photoStage.width * 0.225; y: photoStage.height * 0.022
                width: photoStage.width * 0.140; height: 18; radius: 5
                color: Qt.rgba(0.06, 0.08, 0.12, 0.85)
                border.color: Backend.outLt > 0.04 ? Theme.accent : Theme.border
                clip: true
                Rectangle { width: parent.width * Backend.outLt; height: parent.height; color: Theme.accent; opacity: 0.85 }
                Text {
                    anchors.centerIn: parent
                    text: "LT  " + Math.round(Backend.outLt * 100) + "%"
                    color: Backend.outLt > 0.55 ? Theme.background : Theme.foreground
                    font.pixelSize: 9; font.bold: true
                }
            }
            Rectangle {
                x: photoStage.width * 0.635; y: photoStage.height * 0.022
                width: photoStage.width * 0.140; height: 18; radius: 5
                color: Qt.rgba(0.06, 0.08, 0.12, 0.85)
                border.color: Backend.outRt > 0.04 ? Theme.accent : Theme.border
                clip: true
                Rectangle { width: parent.width * Backend.outRt; height: parent.height; color: Theme.accent; opacity: 0.85 }
                Text {
                    anchors.centerIn: parent
                    text: "RT  " + Math.round(Backend.outRt * 100) + "%"
                    color: Backend.outRt > 0.55 ? Theme.background : Theme.foreground
                    font.pixelSize: 9; font.bold: true
                }
            }

            // Bumpers LB / RB
            GlowHotspot { keyName: "LB"; cx: 0.295; cy: 0.108; wFrac: 0.115; hFrac: 0.040; circular: false; angle: -8 }
            GlowHotspot { keyName: "RB"; cx: 0.705; cy: 0.108; wFrac: 0.115; hFrac: 0.040; circular: false; angle: 8 }

            // Side Action (SAX) Buttons S1 / S2 on outer shoulders
            GlowHotspot { keyName: "S1"; cx: 0.174; cy: 0.285; wFrac: 0.032; hFrac: 0.135; circular: false; angle: 16; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "S1" }
            GlowHotspot { keyName: "S2"; cx: 0.826; cy: 0.285; wFrac: 0.032; hFrac: 0.135; circular: false; angle: -16; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "S2" }

            // Faceted D-Pad (4 directions aligned to arms)
            GlowHotspot { keyName: "DUP"; cx: 0.276; cy: 0.260; wFrac: 0.038; hFrac: 0.056; circular: false }
            GlowHotspot { keyName: "DDOWN"; cx: 0.276; cy: 0.370; wFrac: 0.038; hFrac: 0.056; circular: false }
            GlowHotspot { keyName: "DLEFT"; cx: 0.241; cy: 0.315; wFrac: 0.038; hFrac: 0.056; circular: false }
            GlowHotspot { keyName: "DRIGHT"; cx: 0.311; cy: 0.315; wFrac: 0.038; hFrac: 0.056; circular: false }

            // Center Cluster
            GlowHotspot { keyName: "VIEW"; cx: 0.440; cy: 0.315; wFrac: 0.038; circular: true }
            GlowHotspot { keyName: "MENU"; cx: 0.560; cy: 0.315; wFrac: 0.038; circular: true }
            GlowHotspot { keyName: "HOME"; cx: 0.500; cy: 0.492; wFrac: 0.052; circular: true }
            GlowHotspot { keyName: "PROFILE"; cx: 0.500; cy: 0.578; wFrac: 0.052; hFrac: 0.034; circular: false; accentTint: Theme.warning; showIdleHint: root.interactive; hintLabel: "PROF" }

            // Mechanical ABXY Diamond (aligned dead-center on rendered Y/X/B/A buttons)
            GlowHotspot { keyName: "Y"; cx: 0.722; cy: 0.233; wFrac: 0.052; circular: true; accentTint: Theme.warning }
            GlowHotspot { keyName: "X"; cx: 0.669; cy: 0.315; wFrac: 0.052; circular: true; accentTint: Theme.accent }
            GlowHotspot { keyName: "B"; cx: 0.773; cy: 0.315; wFrac: 0.052; circular: true; accentTint: Theme.danger }
            GlowHotspot { keyName: "A"; cx: 0.722; cy: 0.398; wFrac: 0.052; circular: true; accentTint: Theme.success }

            // Live Moving Hall Effect Stick Reticles directly over LS & RS sockets
            Item {
                readonly property real wellD: photoStage.width * 0.118
                x: photoStage.width * 0.382 - wellD / 2
                y: photoStage.height * 0.488 - wellD / 2
                width: wellD; height: wellD

                Rectangle {
                    anchors.fill: parent; radius: width / 2
                    color: root.isPressed("LS") ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30) : "transparent"
                    border.width: (root.isPressed("LS") || Math.hypot(Backend.outLx, Backend.outLy) > 0.04) ? 2 : 0
                    border.color: Theme.accent
                }
                Rectangle {
                    property real dotD: parent.width * 0.24
                    width: dotD; height: dotD; radius: dotD / 2
                    x: (parent.width - dotD) / 2 + Math.max(-1, Math.min(1, Backend.outLx)) * (parent.width * 0.34)
                    y: (parent.height - dotD) / 2 + Math.max(-1, Math.min(1, Backend.outLy)) * (parent.height * 0.34)
                    color: Theme.accent
                    border.width: 1.5; border.color: "#ffffff"
                    visible: Math.hypot(Backend.outLx, Backend.outLy) > 0.02 || root.isPressed("LS")
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: root.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: root.selectBtn("LS")
                }
            }

            Item {
                readonly property real wellD: photoStage.width * 0.118
                x: photoStage.width * 0.618 - wellD / 2
                y: photoStage.height * 0.488 - wellD / 2
                width: wellD; height: wellD

                Rectangle {
                    anchors.fill: parent; radius: width / 2
                    color: root.isPressed("RS") ? Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0.30) : "transparent"
                    border.width: (root.isPressed("RS") || Backend.sniperActive || Math.hypot(Backend.outRx, Backend.outRy) > 0.04) ? 2 : 0
                    border.color: Backend.sniperActive ? Theme.warning : Theme.accent
                }
                Rectangle {
                    property real dotD: parent.width * 0.24
                    width: dotD; height: dotD; radius: dotD / 2
                    x: (parent.width - dotD) / 2 + Math.max(-1, Math.min(1, Backend.outRx)) * (parent.width * 0.34)
                    y: (parent.height - dotD) / 2 + Math.max(-1, Math.min(1, Backend.outRy)) * (parent.height * 0.34)
                    color: Backend.sniperActive ? Theme.warning : Theme.accent
                    border.width: 1.5; border.color: "#ffffff"
                    visible: Math.hypot(Backend.outRx, Backend.outRy) > 0.02 || root.isPressed("RS") || Backend.sniperActive
                }
                MouseArea {
                    anchors.fill: parent; cursorShape: root.interactive ? Qt.PointingHandCursor : Qt.ArrowCursor
                    onClicked: root.selectBtn("RS")
                }
            }

            // 5 Mechanical G-Keys (G1–G5) directly over the 5 rendered chin buttons
            GlowHotspot { keyName: "G1"; cx: 0.374; cy: 0.654; wFrac: 0.052; hFrac: 0.032; circular: false; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "G1"; compactBadge: true }
            GlowHotspot { keyName: "G2"; cx: 0.437; cy: 0.654; wFrac: 0.052; hFrac: 0.032; circular: false; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "G2"; compactBadge: true }
            GlowHotspot { keyName: "G3"; cx: 0.500; cy: 0.654; wFrac: 0.052; hFrac: 0.032; circular: false; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "G3"; compactBadge: true }
            GlowHotspot { keyName: "G4"; cx: 0.563; cy: 0.654; wFrac: 0.052; hFrac: 0.032; circular: false; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "G4"; compactBadge: true }
            GlowHotspot { keyName: "G5"; cx: 0.626; cy: 0.654; wFrac: 0.052; hFrac: 0.032; circular: false; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "G5"; compactBadge: true }
        }

        // ============== BACK VIEW OVERLAYS (4 SCULPTED REAR PADDLES P1–P4) ==============
        Item {
            anchors.fill: parent
            visible: root.backView

            // Triggers on back view (RT on left of back image, LT on right of back image)
            Rectangle {
                x: photoStage.width * 0.228; y: photoStage.height * 0.165
                width: photoStage.width * 0.095; height: photoStage.height * 0.068; radius: 8
                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Backend.outRt * 0.65)
                border.width: Backend.outRt > 0.04 ? 2 : 0; border.color: Theme.accent
                Text {
                    visible: Backend.outRt > 0.04
                    anchors.centerIn: parent; text: "RT " + Math.round(Backend.outRt * 100) + "%"
                    color: "#ffffff"; font.pixelSize: 10; font.bold: true
                }
            }
            Rectangle {
                x: photoStage.width * 0.677; y: photoStage.height * 0.165
                width: photoStage.width * 0.095; height: photoStage.height * 0.068; radius: 8
                color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, Backend.outLt * 0.65)
                border.width: Backend.outLt > 0.04 ? 2 : 0; border.color: Theme.accent
                Text {
                    visible: Backend.outLt > 0.04
                    anchors.centerIn: parent; text: "LT " + Math.round(Backend.outLt * 100) + "%"
                    color: "#ffffff"; font.pixelSize: 10; font.bold: true
                }
            }

            // 4 Sculpted Rear Paddles aligned pixel-perfectly onto the rendered paddles
            GlowHotspot { keyName: "P4"; cx: 0.352; cy: 0.495; wFrac: 0.056; hFrac: 0.305; circular: false; angle: 5; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "P4" }
            GlowHotspot { keyName: "P3"; cx: 0.418; cy: 0.495; wFrac: 0.052; hFrac: 0.295; circular: false; angle: 3; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "P3" }
            GlowHotspot { keyName: "P2"; cx: 0.582; cy: 0.495; wFrac: 0.052; hFrac: 0.295; circular: false; angle: -3; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "P2" }
            GlowHotspot { keyName: "P1"; cx: 0.648; cy: 0.495; wFrac: 0.056; hFrac: 0.305; circular: false; angle: -5; accentTint: Theme.success; showIdleHint: root.interactive; hintLabel: "P1" }

            // Side SAX callouts visible from rear shoulders too
            GlowHotspot { keyName: "S2"; cx: 0.178; cy: 0.305; wFrac: 0.036; hFrac: 0.11; circular: false; angle: 16; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "S2" }
            GlowHotspot { keyName: "S1"; cx: 0.822; cy: 0.305; wFrac: 0.036; hFrac: 0.11; circular: false; angle: -16; accentTint: Theme.accent; showIdleHint: root.interactive; hintLabel: "S1" }
        }
    }
}
