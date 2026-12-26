import QtQuick

Canvas {
    id: icon
    property string name: "overview"
    property color color: Theme.muted
    property real strokeWidth: 1.6

    implicitWidth: 16
    implicitHeight: 16
    width: 16
    height: 16

    onNameChanged: requestPaint()
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()

    onPaint: {
        var ctx = getContext("2d")
        ctx.reset()
        ctx.clearRect(0, 0, width, height)
        ctx.strokeStyle = color
        ctx.fillStyle = color
        ctx.lineWidth = strokeWidth
        ctx.lineCap = "round"
        ctx.lineJoin = "round"

        var w = width
        var h = height
        var cx = w / 2
        var cy = h / 2

        if (name === "overview") {
            ctx.beginPath()
            ctx.arc(cx, cy, w * 0.38, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(cx, cy, w * 0.12, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "mappings") {
            var s = w * 0.30
            var g = w * 0.14
            ctx.strokeRect(g, g, s, s)
            ctx.strokeRect(w - g - s, g, s, s)
            ctx.strokeRect(g, h - g - s, s, s)
            ctx.strokeRect(w - g - s, h - g - s, s, s)
        } else if (name === "sticks") {
            ctx.beginPath()
            ctx.arc(cx, cy, w * 0.34, 0, Math.PI * 2)
            ctx.stroke()
            ctx.beginPath()
            ctx.moveTo(cx, h * 0.06); ctx.lineTo(cx, h * 0.24)
            ctx.moveTo(cx, h * 0.76); ctx.lineTo(cx, h * 0.94)
            ctx.moveTo(w * 0.06, cy); ctx.lineTo(w * 0.24, cy)
            ctx.moveTo(w * 0.76, cy); ctx.lineTo(w * 0.94, cy)
            ctx.stroke()
        } else if (name === "lighting") {
            ctx.beginPath()
            ctx.moveTo(cx, h * 0.10)
            ctx.lineTo(w * 0.86, cy)
            ctx.lineTo(cx, h * 0.90)
            ctx.lineTo(w * 0.14, cy)
            ctx.closePath()
            ctx.stroke()
            ctx.beginPath()
            ctx.arc(cx, cy, w * 0.11, 0, Math.PI * 2)
            ctx.fill()
        } else if (name === "profiles") {
            ctx.beginPath()
            ctx.moveTo(w * 0.14, h * 0.26); ctx.lineTo(w * 0.86, h * 0.26)
            ctx.moveTo(w * 0.14, cy);        ctx.lineTo(w * 0.86, cy)
            ctx.moveTo(w * 0.14, h * 0.74); ctx.lineTo(w * 0.64, h * 0.74)
            ctx.stroke()
        } else if (name === "bolt") {
            ctx.beginPath()
            ctx.moveTo(w * 0.58, h * 0.08)
            ctx.lineTo(w * 0.22, h * 0.55)
            ctx.lineTo(w * 0.50, h * 0.55)
            ctx.lineTo(w * 0.42, h * 0.92)
            ctx.lineTo(w * 0.78, h * 0.45)
            ctx.lineTo(w * 0.50, h * 0.45)
            ctx.closePath()
            ctx.fill()
        }
    }
}
