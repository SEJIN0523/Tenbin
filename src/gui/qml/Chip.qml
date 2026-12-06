import QtQuick
import TenbinUi

Rectangle {
    property string text
    property string tone: "neutral"   // neutral | good | warn
    color: tone === "good" ? Theme.goodBg : tone === "warn" ? Theme.warnBg : Theme.card
    border.color: tone === "good" ? "#BFE3D1" : tone === "warn" ? "#F5D3A8" : "#DDE1E7"
    radius: height / 2
    implicitHeight: 30
    implicitWidth: t.implicitWidth + 24
    Text {
        id: t
        anchors.centerIn: parent
        text: parent.text
        font.pixelSize: 13
        color: parent.tone === "good" ? Theme.good : parent.tone === "warn" ? Theme.warn : Theme.ink
    }
}
