import QtQuick
import TenbinUi

Item {
    property real fraction: 0
    property color color: Theme.resp
    property string centerText: ""
    property string subText: ""
    implicitWidth: 200
    implicitHeight: 200
    Canvas {
        id: cv
        anchors.fill: parent
        property real f: parent.fraction
        onFChanged: requestPaint()
        onPaint: {
            var c = getContext("2d")
            c.reset()
            var r = Math.min(width, height) / 2 - 10
            c.lineWidth = 16
            c.strokeStyle = Theme.bg
            c.beginPath(); c.arc(width / 2, height / 2, r, 0, 2 * Math.PI); c.stroke()
            c.strokeStyle = parent.color
            c.lineCap = "round"
            c.beginPath()
            c.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + 2 * Math.PI * Math.max(0.001, f))
            c.stroke()
        }
    }
    Column {
        anchors.centerIn: parent
        spacing: 4
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: centerText; font.pixelSize: 40; font.bold: true; color: Theme.ink }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: subText; font.pixelSize: 13; color: Theme.muted }
    }
}
