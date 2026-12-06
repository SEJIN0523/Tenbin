import QtQuick
import QtQuick.Controls.Basic
import TenbinUi

// Primary (dark) or secondary (outlined) button, 44 px tall.
Button {
    id: b
    property bool primary: false
    property color textColor: primary ? "#FFFFFF" : Theme.ink
    implicitHeight: 44
    leftPadding: 18
    rightPadding: 18
    font.pixelSize: 14
    font.weight: primary ? Font.DemiBold : Font.Normal
    contentItem: Text {
        text: b.text
        font: b.font
        color: b.enabled ? b.textColor : Theme.faint
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 10
        color: b.primary ? (b.enabled ? (b.down ? "#2A2E37" : Theme.ink) : "#C4C9D2")
                         : (b.down ? Theme.bg : (b.hovered ? "#F6F7F9" : Theme.card))
        border.color: b.primary ? "transparent" : "#CDD2DA"
        border.width: 1
    }
}
