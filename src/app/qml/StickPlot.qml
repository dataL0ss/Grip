import QtQuick

Item {
    id: root
    property string label: "Stick"
    property real rawX: 0
    property real rawY: 0
    property real outX: 0
    property real outY: 0
    property real deadzone: 0.04

    implicitWidth: 180
    implicitHeight: 204

    onRawXChanged: canvas.requestPaint()
    onRawYChanged: canvas.requestPaint()
    onOutXChanged: canvas.requestPaint()
    onOutYChanged: canvas.requestPaint()
    onDeadzoneChanged: canvas.requestPaint()

    Connections {
        target: Theme
        function onChanged() { canvas.requestPaint() }
    }

    Column {
        anchors.fill: parent
        spacing: 6

        Canvas {
            id: canvas
            width: root.width
            height: root.width

            onPaint: {
                var ctx = getContext("2d")
                ctx.reset()
                var cx = width / 2
                var cy = height / 2
                var r = Math.min(cx, cy) - 8

                // Outer boundary
                ctx.fillStyle = Theme.surfaceAlt
                ctx.beginPath()
                ctx.arc(cx, cy, r, 0, Math.PI * 2)
                ctx.fill()
                ctx.strokeStyle = Theme.border
                ctx.lineWidth = 1.5
                ctx.stroke()

                // Crosshair
                ctx.strokeStyle = Theme.border
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.moveTo(cx - r, cy); ctx.lineTo(cx + r, cy)
                ctx.moveTo(cx, cy - r); ctx.lineTo(cx, cy + r)
                ctx.stroke()

                // Deadzone ring
                if (root.deadzone > 0.005) {
                    ctx.strokeStyle = Theme.warning
                    ctx.lineWidth = 1
                    ctx.beginPath()
                    ctx.arc(cx, cy, r * root.deadzone, 0, Math.PI * 2)
                    ctx.stroke()
                }

                // Raw Hall Effect position (hollow ring)
                var rx = cx + Math.max(-1, Math.min(1, root.rawX)) * r
                var ry = cy + Math.max(-1, Math.min(1, root.rawY)) * r
                ctx.strokeStyle = Theme.muted
                ctx.lineWidth = 2
                ctx.beginPath()
                ctx.arc(rx, ry, 5, 0, Math.PI * 2)
                ctx.stroke()

                // Processed output position (filled accent dot)
                var ox = cx + Math.max(-1, Math.min(1, root.outX)) * r
                var oy = cy + Math.max(-1, Math.min(1, root.outY)) * r
                ctx.fillStyle = Theme.accent
                ctx.beginPath()
                ctx.arc(ox, oy, 6, 0, Math.PI * 2)
                ctx.fill()
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: root.label + "  (" + root.outX.toFixed(2) + ", " + root.outY.toFixed(2) + ")"
            color: Theme.muted
            font.pixelSize: 11
        }
    }
}
