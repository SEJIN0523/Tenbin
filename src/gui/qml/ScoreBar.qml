import QtQuick
import TenbinUi

// Bar on a 0-2000 scale with a tick at the 1000 reference.
Item {
    property real value: 0
    property color color: Theme.perf
    property int thickness: 8
    implicitHeight: thickness
    Rectangle { anchors.fill: parent; radius: height / 2; color: Theme.bg }
    Rectangle {
        height: parent.height
        radius: height / 2
        color: parent.color
        width: parent.width * Math.max(0.01, Math.min(1, parent.value / 2000))
    }
    Rectangle { x: parent.width / 2 - 1; y: -4; width: 2; height: parent.height + 8; color: Theme.ink; opacity: 0.8 }
}
