import QtQuick
import QtQuick.Controls

Button {
    id: control

    // "default" | "accent" | "warning" | "danger" | "subtle"
    property string variant: "default"
    property bool active: false
    property string tooltipText: ""
    property int padX: 12
    property int buttonHeight: 30
    property int pixelSize: 12

    readonly property color toneColor: {
        if (variant === "danger") return Theme.danger
        if (variant === "warning") return Theme.warning
        if (variant === "accent") return Theme.accent
        return Theme.accent
    }

    readonly property color fillColor: {
        if (!enabled) return Qt.rgba(Theme.surfaceAlt.r, Theme.surfaceAlt.g, Theme.surfaceAlt.b, 0.45)
        if (active) {
            return hovered ? Qt.lighter(toneColor, 1.08) : toneColor
        }
        if (variant === "subtle") {
            return hovered ? Theme.surfaceAlt : "transparent"
        }
        return hovered ? Qt.lighter(Theme.surfaceAlt, 1.15) : Theme.surfaceAlt
    }

    readonly property color strokeColor: {
        if (!enabled) return Qt.rgba(Theme.border.r, Theme.border.g, Theme.border.b, 0.5)
        if (active) return toneColor
        return hovered ? Qt.rgba(Theme.foreground.r, Theme.foreground.g, Theme.foreground.b, 0.28) : Theme.border
    }

    readonly property color labelColor: {
        if (!enabled) return Theme.muted
        if (active) return Theme.background
        return Theme.foreground
    }

    implicitHeight: buttonHeight
    implicitWidth: Math.max(48, labelText.implicitWidth + padX * 2)
    hoverEnabled: true
    opacity: enabled ? 1.0 : 0.52

    scale: (down && enabled) ? 0.97 : 1.0
    Behavior on scale {
        NumberAnimation { duration: 90; easing.type: Easing.OutCubic }
    }

    ToolTip.visible: hovered && tooltipText.length > 0
    ToolTip.delay: 350
    ToolTip.text: tooltipText

    background: Rectangle {
        radius: 6
        color: control.fillColor
        border.width: 1
        border.color: control.strokeColor

        Behavior on color {
            ColorAnimation { duration: 130; easing.type: Easing.OutCubic }
        }
        Behavior on border.color {
            ColorAnimation { duration: 130; easing.type: Easing.OutCubic }
        }
    }

    contentItem: Text {
        id: labelText
        text: control.text
        color: control.labelColor
        font.pixelSize: control.pixelSize
        font.weight: control.active ? Font.DemiBold : Font.Medium
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight

        Behavior on color {
            ColorAnimation { duration: 130; easing.type: Easing.OutCubic }
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.NoButton
        cursorShape: control.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
    }
}
