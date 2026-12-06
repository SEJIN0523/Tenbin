import QtQuick
import TenbinUi

// Balance scale: tilts toward the better side. tilt > 0 = right (B) is better.
Item {
    property real tilt: 0
    implicitWidth: 220
    implicitHeight: 70
    Item {
        id: beam
        width: parent.width
        height: 40
        transformOrigin: Item.Center
        rotation: Math.max(-14, Math.min(14, parent.tilt))
        Behavior on rotation { NumberAnimation { duration: 400; easing.type: Easing.OutCubic } }
        Rectangle { x: 20; y: 18; width: parent.width - 40; height: 3; radius: 2; color: Theme.ink }
        Rectangle { x: 6; y: 23; width: 30; height: 10; radius: 3; color: Theme.osA }
        Rectangle { x: parent.width - 36; y: 23; width: 30; height: 10; radius: 3; color: Theme.osB }
    }
    Rectangle { x: parent.width / 2 - 1.5; y: 19; width: 3; height: 42; color: Theme.ink }
    Rectangle { x: parent.width / 2 - 14; y: 60; width: 28; height: 3; radius: 2; color: Theme.ink }
    Rectangle { x: parent.width / 2 - 4; y: 16; width: 8; height: 8; radius: 4; color: Theme.ink }
}
