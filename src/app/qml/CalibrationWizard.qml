import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

Popup {
    id: wizard
    modal: true
    focus: true
    anchors.centerIn: Overlay.overlay
    width: Math.min(720, Overlay.overlay ? Overlay.overlay.width - 60 : 720)
    height: Math.min(540, Overlay.overlay ? Overlay.overlay.height - 60 : 540)
    closePolicy: Popup.CloseOnEscape

    // step: 0 = Center Rest, 1 = 360 Sweep, 2 = Triggers, 3 = Summary
    property int step: 0
    property real centerProgress: 0
    property int centerSamples: 0
    property real sumLx: 0
    property real sumLy: 0
    property real sumRx: 0
    property real sumRy: 0
    property int lxCenter: 0
    property int lyCenter: 0
    property int rxCenter: 0
    property int ryCenter: 0

    property int minLx: 0; property int maxLx: 0
    property int minLy: 0; property int maxLy: 0
    property int minRx: 0; property int maxRx: 0
    property int minRy: 0; property int maxRy: 0
    property var leftSectors: [false, false, false, false, false, false, false, false]
    property var rightSectors: [false, false, false, false, false, false, false, false]
    property var leftTrail: []
    property var rightTrail: []

    property int ltMin: 0; property int ltMax: 1023
    property int rtMin: 0; property int rtMax: 1023
    property int ltPeak: 0; property int rtPeak: 0

    function begin() {
        step = 0
        centerProgress = 0
        centerSamples = 0
        sumLx = 0; sumLy = 0; sumRx = 0; sumRy = 0
        minLx = 0; maxLx = 0; minLy = 0; maxLy = 0
        minRx = 0; maxRx = 0; minRy = 0; maxRy = 0
        leftSectors = [false, false, false, false, false, false, false, false]
        rightSectors = [false, false, false, false, false, false, false, false]
        leftTrail = []
        rightTrail = []
        ltMin = Backend.rawLtInt; rtMin = Backend.rawRtInt
        ltPeak = ltMin; rtPeak = rtMin
        open()
        centerTimer.restart()
    }

    function countTrue(arr) {
        var c = 0
        for (var i = 0; i < arr.length; i++) if (arr[i]) c++
        return c
    }

    function computeScale(span, full) {
        if (span < 12000) return 1.0
        return Math.max(0.82, Math.min(1.38, full / span))
    }

    function commitCalibration() {
        var cal = {
            lx_center: lxCenter,
            ly_center: lyCenter,
            rx_center: rxCenter,
            ry_center: ryCenter,
            lx_scale_neg: computeScale(lxCenter - minLx, 32768.0),
            lx_scale_pos: computeScale(maxLx - lxCenter, 32767.0),
            ly_scale_neg: computeScale(lyCenter - minLy, 32768.0),
            ly_scale_pos: computeScale(maxLy - lyCenter, 32767.0),
            rx_scale_neg: computeScale(rxCenter - minRx, 32768.0),
            rx_scale_pos: computeScale(maxRx - rxCenter, 32767.0),
            ry_scale_neg: computeScale(ryCenter - minRy, 32768.0),
            ry_scale_pos: computeScale(maxRy - ryCenter, 32767.0),
            lt_min: Math.max(0, Math.min(400, ltMin)),
            lt_max: Math.max(250, Math.min(1023, ltPeak > ltMin + 150 ? ltPeak : 1023)),
            rt_min: Math.max(0, Math.min(400, rtMin)),
            rt_max: Math.max(250, Math.min(1023, rtPeak > rtMin + 150 ? rtPeak : 1023))
        }
        Backend.saveCalibration(cal)
        Backend.testRumble(80, 140, 180)
        close()
    }

    Timer {
        id: centerTimer
        interval: 40
        repeat: true
        running: false
        onTriggered: {
            if (!wizard.opened || wizard.step !== 0) { stop(); return }
            wizard.sumLx += Backend.rawLxInt
            wizard.sumLy += Backend.rawLyInt
            wizard.sumRx += Backend.rawRxInt
            wizard.sumRy += Backend.rawRyInt
            wizard.centerSamples++
            wizard.ltMin = Math.min(wizard.ltMin, Backend.rawLtInt)
            wizard.rtMin = Math.min(wizard.rtMin, Backend.rawRtInt)
            wizard.centerProgress = Math.min(1.0, wizard.centerSamples / 50.0)
            centerRing.requestPaint()
            if (wizard.centerSamples >= 50) {
                stop()
                wizard.lxCenter = Math.round(wizard.sumLx / wizard.centerSamples)
                wizard.lyCenter = Math.round(wizard.sumLy / wizard.centerSamples)
                wizard.rxCenter = Math.round(wizard.sumRx / wizard.centerSamples)
                wizard.ryCenter = Math.round(wizard.sumRy / wizard.centerSamples)
                wizard.minLx = wizard.lxCenter; wizard.maxLx = wizard.lxCenter
                wizard.minLy = wizard.lyCenter; wizard.maxLy = wizard.lyCenter
                wizard.minRx = wizard.rxCenter; wizard.maxRx = wizard.rxCenter
                wizard.minRy = wizard.ryCenter; wizard.maxRy = wizard.ryCenter
                Backend.testRumble(0, 110, 120)
                wizard.step = 1
            }
        }
    }

    Connections {
        target: Backend
        function onLiveFrameChanged() {
            if (!wizard.opened) return
            if (wizard.step === 1) {
                var lx = Backend.rawLxInt; var ly = Backend.rawLyInt
                var rx = Backend.rawRxInt; var ry = Backend.rawRyInt
                wizard.minLx = Math.min(wizard.minLx, lx); wizard.maxLx = Math.max(wizard.maxLx, lx)
                wizard.minLy = Math.min(wizard.minLy, ly); wizard.maxLy = Math.max(wizard.maxLy, ly)
                wizard.minRx = Math.min(wizard.minRx, rx); wizard.maxRx = Math.max(wizard.maxRx, rx)
                wizard.minRy = Math.min(wizard.minRy, ry); wizard.maxRy = Math.max(wizard.maxRy, ry)

                var nlx = (lx - wizard.lxCenter) / 32768.0
                var nly = (ly - wizard.lyCenter) / 32768.0
                var nrx = (rx - wizard.rxCenter) / 32768.0
                var nry = (ry - wizard.ryCenter) / 32768.0

                if (Math.hypot(nlx, nly) > 0.72) {
                    var la = Math.atan2(nly, nlx); if (la < 0) la += Math.PI * 2
                    var ls = Math.floor((la / (Math.PI * 2)) * 8) % 8
                    if (!wizard.leftSectors[ls]) {
                        var lc = wizard.leftSectors.slice(); lc[ls] = true; wizard.leftSectors = lc
                    }
                    if (wizard.leftTrail.length < 360) wizard.leftTrail.push([nlx, nly])
                }
                if (Math.hypot(nrx, nry) > 0.72) {
                    var ra = Math.atan2(nry, nrx); if (ra < 0) ra += Math.PI * 2
                    var rs = Math.floor((ra / (Math.PI * 2)) * 8) % 8
                    if (!wizard.rightSectors[rs]) {
                        var rc = wizard.rightSectors.slice(); rc[rs] = true; wizard.rightSectors = rc
                    }
                    if (wizard.rightTrail.length < 360) wizard.rightTrail.push([nrx, nry])
                }
                leftSweepCanvas.requestPaint()
                rightSweepCanvas.requestPaint()
            } else if (wizard.step === 2) {
                wizard.ltPeak = Math.max(wizard.ltPeak, Backend.rawLtInt)
                wizard.rtPeak = Math.max(wizard.rtPeak, Backend.rawRtInt)
            }
        }
    }

    background: Rectangle {
        radius: 14
        color: Theme.surface
        border.color: Theme.accent
        border.width: 1.5
    }

    contentItem: ColumnLayout {
        anchors.fill: parent
        anchors.margins: 20
        spacing: 14

        // Header + Step Pills
        RowLayout {
            Layout.fillWidth: true
            ColumnLayout {
                spacing: 2
                Text { text: "Grip Hall Effect Calibration Wizard"; color: Theme.foreground; font.pixelSize: 19; font.bold: true }
                Text { text: "Clean-room calibration for both Hall Effect thumbsticks and analog/instant triggers"; color: Theme.muted; font.pixelSize: 12 }
            }
            Item { Layout.fillWidth: true }
            Button {
                text: "✕"
                onClicked: wizard.close()
                background: Rectangle { radius: 6; color: Theme.surfaceAlt }
                contentItem: Text { text: "✕"; color: Theme.muted; font.pixelSize: 13; horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter; leftPadding: 10; rightPadding: 10 }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: ["1. Resting Center", "2. 360° Rim Sweep", "3. Trigger Travel"]
                delegate: Rectangle {
                    required property string modelData
                    required property int index
                    Layout.fillWidth: true; height: 28; radius: 6
                    color: wizard.step === index ? Theme.accent : (wizard.step > index ? Theme.success : Theme.surfaceAlt)
                    Text {
                        anchors.centerIn: parent; text: modelData
                        color: wizard.step >= index ? Theme.background : Theme.muted
                        font.pixelSize: 11; font.bold: true
                    }
                }
            }
        }

        // Step Body
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: wizard.step

            // STEP 0: Resting Center
            ColumnLayout {
                spacing: 14
                Item { Layout.fillHeight: true }
                Canvas {
                    id: centerRing
                    Layout.alignment: Qt.AlignHCenter
                    width: 160; height: 160
                    onPaint: {
                        var ctx = getContext("2d")
                        ctx.reset()
                        var cx = width / 2; var cy = height / 2; var r = 64
                        ctx.strokeStyle = Theme.surfaceAlt; ctx.lineWidth = 10
                        ctx.beginPath(); ctx.arc(cx, cy, r, 0, Math.PI * 2); ctx.stroke()
                        ctx.strokeStyle = Theme.accent; ctx.lineWidth = 10; ctx.lineCap = "round"
                        ctx.beginPath()
                        ctx.arc(cx, cy, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * wizard.centerProgress)
                        ctx.stroke()
                        ctx.fillStyle = Theme.foreground; ctx.font = "bold 22px sans-serif"; ctx.textAlign = "center"
                        ctx.fillText(Math.round(wizard.centerProgress * 100) + "%", cx, cy + 8)
                    }
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Set the controller down and leave both sticks & triggers untouched (2 seconds)…"
                    color: Theme.foreground; font.pixelSize: 14; font.bold: true
                }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Live raw: LS (" + Backend.rawLxInt + ", " + Backend.rawLyInt + ")  ·  RS (" + Backend.rawRxInt + ", " + Backend.rawRyInt + ")"
                    color: Theme.muted; font.pixelSize: 12
                }
                Item { Layout.fillHeight: true }
            }

            // STEP 1: 360° Rim Sweep
            ColumnLayout {
                spacing: 12
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Slowly rotate BOTH thumbsticks 2 full circles along the outer rim until all 8 sectors light up green."
                    color: Theme.foreground; font.pixelSize: 13; font.bold: true
                }
                RowLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 24
                    Item { Layout.fillWidth: true }

                    ColumnLayout {
                        spacing: 6
                        Canvas {
                            id: leftSweepCanvas
                            width: 210; height: 210
                            onPaint: {
                                var ctx = getContext("2d"); ctx.reset()
                                var cx = width / 2; var cy = height / 2; var r = 88
                                for (var s = 0; s < 8; s++) {
                                    var a0 = (s / 8) * Math.PI * 2
                                    var a1 = ((s + 1) / 8) * Math.PI * 2
                                    ctx.beginPath()
                                    ctx.arc(cx, cy, r, a0 + 0.05, a1 - 0.05)
                                    ctx.strokeStyle = wizard.leftSectors[s] ? Theme.success : Theme.border
                                    ctx.lineWidth = 8; ctx.stroke()
                                }
                                ctx.fillStyle = Theme.surfaceAlt
                                ctx.beginPath(); ctx.arc(cx, cy, r - 10, 0, Math.PI * 2); ctx.fill()
                                ctx.fillStyle = Theme.accent
                                for (var i = 0; i < wizard.leftTrail.length; i++) {
                                    var px = cx + Math.max(-1, Math.min(1, wizard.leftTrail[i][0])) * (r - 12)
                                    var py = cy + Math.max(-1, Math.min(1, wizard.leftTrail[i][1])) * (r - 12)
                                    ctx.fillRect(px - 1.5, py - 1.5, 3, 3)
                                }
                                var curX = cx + Math.max(-1, Math.min(1, Backend.rawLx)) * (r - 12)
                                var curY = cy + Math.max(-1, Math.min(1, Backend.rawLy)) * (r - 12)
                                ctx.beginPath(); ctx.arc(curX, curY, 6, 0, Math.PI * 2)
                                ctx.fillStyle = Theme.foreground; ctx.fill()
                            }
                        }
                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Left Stick · " + wizard.countTrue(wizard.leftSectors) + "/8 sectors"
                            color: wizard.countTrue(wizard.leftSectors) === 8 ? Theme.success : Theme.muted
                            font.pixelSize: 12; font.bold: true
                        }
                    }

                    ColumnLayout {
                        spacing: 6
                        Canvas {
                            id: rightSweepCanvas
                            width: 210; height: 210
                            onPaint: {
                                var ctx = getContext("2d"); ctx.reset()
                                var cx = width / 2; var cy = height / 2; var r = 88
                                for (var s = 0; s < 8; s++) {
                                    var a0 = (s / 8) * Math.PI * 2
                                    var a1 = ((s + 1) / 8) * Math.PI * 2
                                    ctx.beginPath()
                                    ctx.arc(cx, cy, r, a0 + 0.05, a1 - 0.05)
                                    ctx.strokeStyle = wizard.rightSectors[s] ? Theme.success : Theme.border
                                    ctx.lineWidth = 8; ctx.stroke()
                                }
                                ctx.fillStyle = Theme.surfaceAlt
                                ctx.beginPath(); ctx.arc(cx, cy, r - 10, 0, Math.PI * 2); ctx.fill()
                                ctx.fillStyle = Theme.accent
                                for (var i = 0; i < wizard.rightTrail.length; i++) {
                                    var px = cx + Math.max(-1, Math.min(1, wizard.rightTrail[i][0])) * (r - 12)
                                    var py = cy + Math.max(-1, Math.min(1, wizard.rightTrail[i][1])) * (r - 12)
                                    ctx.fillRect(px - 1.5, py - 1.5, 3, 3)
                                }
                                var curX = cx + Math.max(-1, Math.min(1, Backend.rawRx)) * (r - 12)
                                var curY = cy + Math.max(-1, Math.min(1, Backend.rawRy)) * (r - 12)
                                ctx.beginPath(); ctx.arc(curX, curY, 6, 0, Math.PI * 2)
                                ctx.fillStyle = Theme.foreground; ctx.fill()
                            }
                        }
                        Text {
                            Layout.alignment: Qt.AlignHCenter
                            text: "Right Stick · " + wizard.countTrue(wizard.rightSectors) + "/8 sectors"
                            color: wizard.countTrue(wizard.rightSectors) === 8 ? Theme.success : Theme.muted
                            font.pixelSize: 12; font.bold: true
                        }
                    }

                    Item { Layout.fillWidth: true }
                }
            }

            // STEP 2: Trigger Travel
            ColumnLayout {
                spacing: 16
                Item { Layout.fillHeight: true }
                Text {
                    Layout.alignment: Qt.AlignHCenter
                    text: "Fully squeeze BOTH triggers (LT & RT) once, then click Save Calibration."
                    color: Theme.foreground; font.pixelSize: 14; font.bold: true
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Left Trigger (LT)"; color: Theme.foreground; font.pixelSize: 13 }
                        Item { Layout.fillWidth: true }
                        Text { text: "Min " + wizard.ltMin + " · Peak " + wizard.ltPeak + " / 1023"; color: Theme.accent; font.pixelSize: 12 }
                    }
                    Rectangle {
                        Layout.fillWidth: true; height: 22; radius: 7; color: Theme.surfaceAlt
                        Rectangle { width: parent.width * (wizard.ltPeak / 1023.0); height: parent.height; radius: 7; color: Theme.success; opacity: 0.35 }
                        Rectangle { width: parent.width * (Backend.rawLtInt / 1023.0); height: parent.height; radius: 7; color: Theme.accent }
                    }
                }
                ColumnLayout {
                    Layout.fillWidth: true; spacing: 6
                    RowLayout {
                        Layout.fillWidth: true
                        Text { text: "Right Trigger (RT)"; color: Theme.foreground; font.pixelSize: 13 }
                        Item { Layout.fillWidth: true }
                        Text { text: "Min " + wizard.rtMin + " · Peak " + wizard.rtPeak + " / 1023"; color: Theme.accent; font.pixelSize: 12 }
                    }
                    Rectangle {
                        Layout.fillWidth: true; height: 22; radius: 7; color: Theme.surfaceAlt
                        Rectangle { width: parent.width * (wizard.rtPeak / 1023.0); height: parent.height; radius: 7; color: Theme.success; opacity: 0.35 }
                        Rectangle { width: parent.width * (Backend.rawRtInt / 1023.0); height: parent.height; radius: 7; color: Theme.accent }
                    }
                }
                Item { Layout.fillHeight: true }
            }
        }

        // Footer Navigation
        RowLayout {
            Layout.fillWidth: true
            Button {
                text: "Restart"
                onClicked: wizard.begin()
                background: Rectangle { radius: 6; color: Theme.surfaceAlt; border.color: Theme.border }
                contentItem: Text { text: parent.text; color: Theme.foreground; font.pixelSize: 12; leftPadding: 14; rightPadding: 14; verticalAlignment: Text.AlignVCenter }
            }
            Item { Layout.fillWidth: true }
            Button {
                visible: wizard.step === 1
                text: "Next: Triggers →"
                onClicked: wizard.step = 2
                background: Rectangle { radius: 6; color: Theme.accent }
                contentItem: Text { text: parent.text; color: Theme.background; font.pixelSize: 12; font.bold: true; leftPadding: 16; rightPadding: 16; verticalAlignment: Text.AlignVCenter }
            }
            Button {
                visible: wizard.step === 2
                text: "Save Calibration"
                onClicked: wizard.commitCalibration()
                background: Rectangle { radius: 6; color: Theme.success }
                contentItem: Text { text: parent.text; color: Theme.background; font.pixelSize: 12; font.bold: true; leftPadding: 18; rightPadding: 18; verticalAlignment: Text.AlignVCenter }
            }
        }
    }
}
