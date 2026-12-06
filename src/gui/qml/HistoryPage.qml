import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    signal openResult()
    title: "기록"
    subtitle: "결과 " + Backend.history.length + "개 · " + Backend.resultsDir
    actions: [
        TButton { text: "새로 고침"; onClicked: Backend.refreshHistory() },
        TButton { primary: true; text: Backend.syncing ? "동기화 중..." : "GitHub와 동기화"; enabled: Backend.syncConfigured && !Backend.syncing; onClicked: Backend.sync() }
    ]

    Card {
        visible: !Backend.syncConfigured || Backend.syncLog !== ""
        Layout.fillWidth: true
        Label2 { text: Backend.syncConfigured ? "동기화 기록" : "동기화가 아직 설정되지 않았어요"; kind: "h2" }
        Label2 {
            visible: !Backend.syncConfigured
            Layout.fillWidth: true
            kind: "small"
            font.pixelSize: 14
            text: "여러 OS·여러 PC의 결과를 비공개 GitHub 저장소에 모으려면 터미널에서 한 번 설정하세요:\n  tenbin sync --setup https://github.com/사용자/tenbin-results.git\n자세한 방법은 Tenbin의 docs/sync.md에 있어요."
        }
        Text {
            visible: Backend.syncLog !== ""
            Layout.fillWidth: true
            text: Backend.syncLog
            font.family: "monospace"
            font.pixelSize: 12
            color: Theme.ink2
            wrapMode: Text.Wrap
        }
    }

    Card {
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true
            spacing: 12
            Repeater {
                model: [ ["날짜 (UTC)", 130], ["프로필", 70], ["전원", 64], ["OS", -1], ["이름표", 150], ["성능", 56], ["효율", 56], ["반응성", 56] ]
                delegate: Label2 {
                    required property var modelData
                    text: modelData[0]
                    kind: "small"
                    font.bold: true
                    Layout.preferredWidth: modelData[1] > 0 ? modelData[1] : -1
                    Layout.fillWidth: modelData[1] < 0
                }
            }
        }
        Label2 { visible: Backend.history.length === 0; text: "아직 결과가 없어요."; kind: "small" }
        Repeater {
            model: Backend.history
            delegate: Rectangle {
                required property var modelData
                Layout.fillWidth: true
                implicitHeight: 38
                radius: 8
                color: ma.containsMouse ? Theme.bg : (Backend.resultPath === modelData.path ? "#F3F5FA" : "transparent")
                Rectangle { width: parent.width; height: 1; color: Theme.lineSoft }
                RowLayout {
                    anchors.fill: parent
                    spacing: 12
                    Label2 { text: (modelData.thisMachine ? "" : "◦ ") + Theme.date(modelData.date); Layout.preferredWidth: 130; wrapMode: Text.NoWrap }
                    Label2 { text: modelData.profile; Layout.preferredWidth: 70; color: Theme.ink2 }
                    Label2 { text: Theme.powerName(modelData.power); Layout.preferredWidth: 64; color: Theme.ink2 }
                    Label2 { text: modelData.os; Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                    Label2 { text: modelData.label || "-"; Layout.preferredWidth: 150; elide: Text.ElideRight; wrapMode: Text.NoWrap; color: Theme.ink2 }
                    Label2 { text: Theme.score(modelData.performance); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; color: Theme.perf; font.bold: true }
                    Label2 { text: Theme.score(modelData.efficiency); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; color: Theme.eff; font.bold: true }
                    Label2 { text: Theme.score(modelData.responsiveness); Layout.preferredWidth: 56; horizontalAlignment: Text.AlignRight; color: Theme.resp; font.bold: true }
                }
                MouseArea {
                    id: ma
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { Backend.openResult(modelData.path); root.openResult() }
                }
            }
        }
        Label2 { kind: "small"; text: "◦ = 다른 PC에서 잰 결과. 줄을 누르면 결과 화면에서 열려요." }
    }
    Item { Layout.preferredHeight: 24 }
}
