import QtQuick
import QtQuick.Controls.Basic
import TenbinUi

// Toggle button used in segmented choices.
Button {
    id: s
    property bool selected: false
    checkable: false
    implicitHeight: 40
    leftPadding: 16
    rightPadding: 16
    font.pixelSize: 14
    font.weight: Font.DemiBold
    contentItem: Text {
        text: s.text
        font: s.font
        color: s.selected ? "#FFFFFF" : Theme.ink
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
    }
    background: Rectangle {
        radius: 10
        color: s.selected ? Theme.ink : (s.hovered ? "#F6F7F9" : Theme.card)
        border.color: s.selected ? Theme.ink : "#CDD2DA"
    }
}
