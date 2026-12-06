import QtQuick
import QtQuick.Layouts
import TenbinUi

RowLayout {
    property string power: "ac"
    spacing: 8
    Segment { text: "AC 전원"; selected: parent.power === "ac"; onClicked: parent.power = "ac" }
    Segment { text: "배터리"; selected: parent.power === "battery"; onClicked: parent.power = "battery" }
}
