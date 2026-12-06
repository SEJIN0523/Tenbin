import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

ApplicationWindow {
    id: win
    width: 1280
    height: 840
    minimumWidth: 980
    minimumHeight: 640
    visible: true
    title: "Tenbin"
    color: Theme.bg
    font.pixelSize: 14

    property string page: "run"
    function showPage(name) { page = name }

    readonly property var pages: [
        { key: "run", name: "측정" }, { key: "result", name: "결과" }, { key: "compare", name: "비교" },
        { key: "recommend", name: "추천" }, { key: "history", name: "기록" }, { key: "hardware", name: "하드웨어" }
    ]

    RowLayout {
        anchors.fill: parent
        spacing: 0

        Rectangle {
            Layout.fillHeight: true
            Layout.preferredWidth: 220
            color: Theme.side
            clip: true

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 4

                RowLayout {
                    Layout.bottomMargin: 24
                    Layout.leftMargin: 8
                    Layout.topMargin: 6
                    spacing: 10
                    Canvas {
                        width: 28; height: 28
                        onPaint: {
                            var c = getContext("2d"); c.reset()
                            c.strokeStyle = "#F2F3F5"; c.lineWidth = 1.8; c.lineCap = "round"
                            c.beginPath()
                            c.moveTo(14, 4); c.lineTo(14, 24); c.moveTo(8, 24); c.lineTo(20, 24); c.moveTo(5, 9); c.lineTo(23, 9)
                            c.moveTo(5, 9); c.lineTo(2, 16); c.lineTo(8, 16); c.closePath()
                            c.moveTo(23, 9); c.lineTo(20, 16); c.lineTo(26, 16); c.closePath()
                            c.stroke()
                        }
                    }
                    Text { text: "Tenbin"; color: "#F2F3F5"; font.pixelSize: 21; font.bold: true }
                }

                Repeater {
                    model: win.pages
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: 44
                        radius: 10
                        color: win.page === modelData.key ? Theme.sideActive : (ma.containsMouse ? "#1E2128" : "transparent")
                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 12
                            spacing: 12
                            NavIcon { kind: modelData.key; color: win.page === modelData.key ? "#FFFFFF" : Theme.sideText }
                            Text {
                                elide: Text.ElideRight
                                text: modelData.name
                                color: win.page === modelData.key ? "#FFFFFF" : Theme.sideText
                                font.pixelSize: 15
                                font.weight: win.page === modelData.key ? Font.DemiBold : Font.Normal
                                Layout.fillWidth: true
                            }
                            Rectangle {
                                visible: modelData.key === "run" && Backend.running
                                width: 8; height: 8; radius: 4; color: Theme.resp
                                Layout.rightMargin: 12
                            }
                        }
                        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.page = modelData.key }
                    }
                }

                Item { Layout.fillHeight: true }
                Text {
                    Layout.leftMargin: 10
                    Layout.preferredWidth: 170
                    wrapMode: Text.Wrap
                    text: "v" + Backend.version + "\nscoring v1 · 결과 " + Backend.history.length + "개"
                    color: Theme.faint
                    font.pixelSize: 12
                    lineHeight: 1.3
                }
            }
        }

        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: ["run", "result", "compare", "recommend", "history", "hardware"].indexOf(win.page)
            RunPage {
                onOpenResult: win.page = "result"
                onMinimizeRequested: win.showMinimized()
                onRestoreRequested: if (win.visibility === Window.Minimized) { win.showNormal(); win.raise(); win.requestActivate() }
            }
            ResultPage { onGoRun: win.page = "run" }
            ComparePage { active: win.page === "compare" }
            RecommendPage { active: win.page === "recommend" }
            HistoryPage { onOpenResult: win.page = "result" }
            HardwarePage { active: win.page === "hardware" }
        }
    }
}
