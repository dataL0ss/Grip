import QtQuick

Item {
    id: root
    property var points: [
        {x: 0.0, y: 0.0}, {x: 0.2, y: 0.2}, {x: 0.4, y: 0.4},
        {x: 0.6, y: 0.6}, {x: 0.8, y: 0.8}, {x: 1.0, y: 1.0}
    ]
    property var _dragPoints: null
    readonly property var activePoints: _dragPoints || points
    signal curveEdited(var newPoints)

    implicitWidth: 260
    implicitHeight: 200

    onPointsChanged: canvas.requestPaint()

    Connections {
        target: Theme
        function onChanged() { canvas.requestPaint() }
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        property int pad: 18

        onPaint: {
            var ctx = getContext("2d")
            ctx.reset()
            var w = width - pad * 2
            var h = height - pad * 2
            if (w <= 0 || h <= 0) return

            ctx.fillStyle = Theme.surfaceAlt
            ctx.fillRect(pad, pad, w, h)

            // Grid
            ctx.strokeStyle = Theme.border
            ctx.lineWidth = 1
            for (var i = 0; i <= 4; i++) {
                var gx = pad + (w * i) / 4
                var gy = pad + (h * i) / 4
                ctx.beginPath()
                ctx.moveTo(gx, pad); ctx.lineTo(gx, pad + h)
                ctx.moveTo(pad, gy); ctx.lineTo(pad + w, gy)
                ctx.stroke()
            }

            // Linear reference diagonal
            ctx.strokeStyle = Theme.muted
            ctx.setLineDash([4, 4])
            ctx.beginPath()
            ctx.moveTo(pad, pad + h)
            ctx.lineTo(pad + w, pad)
            ctx.stroke()
            ctx.setLineDash([])

            var pts = root.activePoints
            if (!pts || pts.length < 2) return

            // Curve polyline
            ctx.strokeStyle = Theme.accent
            ctx.lineWidth = 2.5
            ctx.beginPath()
            for (var j = 0; j < pts.length; j++) {
                var px = pad + pts[j].x * w
                var py = pad + (1.0 - pts[j].y) * h
                if (j === 0) ctx.moveTo(px, py)
                else ctx.lineTo(px, py)
            }
            ctx.stroke()

            // Control handles
            for (var k = 0; k < pts.length; k++) {
                var hx = pad + pts[k].x * w
                var hy = pad + (1.0 - pts[k].y) * h
                ctx.fillStyle = (k === 0 || k === pts.length - 1) ? Theme.muted : Theme.accent
                ctx.beginPath()
                ctx.arc(hx, hy, 5.5, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    MouseArea {
        anchors.fill: parent
        property int dragging: -1

        onPressed: function(mouse) {
            var pts = root.activePoints
            if (!pts || pts.length < 3) return
            var pad = canvas.pad
            var w = width - pad * 2
            var h = height - pad * 2
            if (w <= 0 || h <= 0) return
            dragging = -1
            for (var i = 1; i < pts.length - 1; i++) {
                var hx = pad + pts[i].x * w
                var hy = pad + (1.0 - pts[i].y) * h
                if (Math.hypot(mouse.x - hx, mouse.y - hy) <= 14) {
                    dragging = i
                    break
                }
            }
        }

        onPositionChanged: function(mouse) {
            var pts = root.activePoints
            var pad = canvas.pad
            var h = height - pad * 2
            if (dragging <= 0 || !pts || dragging >= pts.length - 1 || h <= 0) return
            var ny = Math.max(0.0, Math.min(1.0, 1.0 - (mouse.y - pad) / h))
            var copy = []
            for (var i = 0; i < pts.length; i++) {
                copy.push({ x: pts[i].x, y: (i === dragging) ? Math.round(ny * 100) / 100 : pts[i].y })
            }
            root._dragPoints = copy
            canvas.requestPaint()
        }

        onReleased: {
            if (dragging > 0) {
                var committed = root._dragPoints
                root._dragPoints = null
                dragging = -1
                if (committed) root.curveEdited(committed)
                canvas.requestPaint()
            }
        }

        onCanceled: {
            root._dragPoints = null
            dragging = -1
            canvas.requestPaint()
        }
    }
}
