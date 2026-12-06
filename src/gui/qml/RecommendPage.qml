import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    property bool active: false
    property var rec: ({})
    property string preset: "balanced"
    property bool needWin: false
    function reload() { rec = Backend.recommend(pt.power) }
    onActiveChanged: if (active) reload()
    Connections { target: Backend; function onHistoryChanged() { if (root.active) root.reload() } }

    readonly property var current: {
        if (!rec.presets) return null
        for (var i = 0; i < rec.presets.length; ++i) if (rec.presets[i].id === preset) return rec.presets[i]
        return null
    }
    readonly property bool ready: rec.systems !== undefined && rec.systems >= 2

    title: "이 PC엔 어떤 OS가 맞을까?"
    subtitle: rec.machine ? rec.machine + " · " + rec.profile + " 프로필 · " + Theme.powerName(rec.power) + " · OS마다 최근 3회 중간값" : "같은 PC에서 잰 OS들을 용도별로 줄 세워요"
    actions: [ PowerToggle { id: pt; onPowerChanged: root.reload() } ]

    Card {
        visible: !root.ready
        Layout.fillWidth: true
        Label2 { text: "추천하려면 이 PC에서 OS가 2개 이상 측정돼야 해요"; kind: "h2" }
        Label2 {
            Layout.fillWidth: true
            kind: "small"
            font.pixelSize: 14
            text: "지금 " + Theme.powerName(pt.power) + "으로 측정된 OS: " + (rec.systems || 0) + "개. 다른 OS에서도 표준 측정을 3번 하고 동기화하면 순위가 나와요."
        }
    }

    Card {
        visible: root.ready
        Layout.fillWidth: true
        Label2 { text: "어디에 쓸 건가요?"; kind: "h2" }
        Flow {
            Layout.fillWidth: true
            spacing: 8
            Repeater {
                model: ["balanced", "performance", "battery", "responsive"]
                delegate: Segment {
                    required property string modelData
                    text: Theme.presetName(modelData)
                    selected: root.preset === modelData
                    onClicked: root.preset = modelData
                }
            }
        }
        Label2 {
            kind: "small"
            font.pixelSize: 13
            text: root.current ? "가중치 · 성능 " + Math.round(root.current.weights[0] * 100) + " · 효율 " + Math.round(root.current.weights[1] * 100) + " · 반응성 " + Math.round(root.current.weights[2] * 100) : ""
        }
    }

    RowLayout {
        visible: root.ready
        Layout.fillWidth: true
        spacing: Theme.gap

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 600
            Layout.alignment: Qt.AlignTop
            spacing: 12
            Rectangle {
                visible: root.needWin
                Layout.fillWidth: true
                implicitHeight: nw.implicitHeight + 24
                radius: 12
                color: Theme.warnBg
                border.color: "#F5D3A8"
                Text { id: nw; x: 16; y: 12; width: parent.width - 32; wrapMode: Text.Wrap; color: Theme.warn; text: "Windows에서만 되는 프로그램이 필요하다고 고르셨어요. 순위와 별개로 Windows가 현실적인 선택일 수 있어요." }
            }
            Repeater {
                model: root.current ? root.current.rows : []
                delegate: Rectangle {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: row.implicitHeight + 40
                    radius: Theme.radius
                    color: Theme.card
                    border.color: modelData.rank === 1 ? Theme.ink : Theme.line
                    border.width: modelData.rank === 1 ? 2 : 1
                    RowLayout {
                        id: row
                        x: 22; y: 20
                        width: parent.width - 44
                        spacing: 18
                        ColumnLayout {
                            Layout.preferredWidth: 64
                            spacing: 2
                            Label2 { Layout.alignment: Qt.AlignHCenter; text: modelData.rank; font.pixelSize: 44; font.bold: true; color: modelData.rank === 1 ? Theme.ink : Theme.faint }
                            Label2 { Layout.alignment: Qt.AlignHCenter; text: (modelData.tied ? "공동 " : "") + modelData.rank + "위"; kind: "small" }
                        }
                        ColumnLayout {
                            Layout.fillWidth: true
                            spacing: 8
                            RowLayout {
                                spacing: 8
                                Label2 { text: modelData.os; font.pixelSize: 19; font.bold: true }
                                Chip { visible: root.needWin && modelData.os.indexOf("Windows") >= 0; tone: "warn"; text: "필요 조건 충족" }
                            }
                            GridLayout {
                                Layout.fillWidth: true
                                columns: 3
                                columnSpacing: 12
                                Repeater {
                                    model: [ { c: "performance", v: modelData.performance }, { c: "efficiency", v: modelData.efficiency }, { c: "responsiveness", v: modelData.responsiveness } ]
                                    delegate: ColumnLayout {
                                        required property var modelData
                                        Layout.fillWidth: true
                                        spacing: 4
                                        Label2 { text: Theme.catName(modelData.c) + "  " + Theme.score(modelData.v); kind: "small"; color: Theme.ink2 }
                                        ScoreBar { Layout.fillWidth: true; thickness: 6; value: modelData.v; color: Theme.catColor(modelData.c) }
                                    }
                                }
                            }
                            Label2 { kind: "small"; text: modelData.runs + "회 측정" + (modelData.partial ? " · 효율은 전력 없이 잰 부분 점수" : "") }
                        }
                        ColumnLayout {
                            spacing: 0
                            Label2 { Layout.alignment: Qt.AlignRight; text: Theme.score(modelData.total); font.pixelSize: 32; font.bold: true }
                            Label2 { Layout.alignment: Qt.AlignRight; text: "용도 점수"; kind: "small" }
                        }
                    }
                }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.preferredWidth: 400
            Layout.alignment: Qt.AlignTop
            spacing: Theme.gap
            Card {
                Layout.fillWidth: true
                Label2 { text: "점수로 못 재는 것"; kind: "h2" }
                Label2 { Layout.fillWidth: true; kind: "small"; font.pixelSize: 13; text: "벤치마크가 모르는 조건이 있으면 체크하세요. 순위는 그대로 두고 따로 알려 줘요." }
                CheckBox { text: "Windows 전용 프로그램이 꼭 필요함"; checked: root.needWin; onToggled: root.needWin = checked }
                CheckBox { text: "안티치트가 있는 온라인 게임" }
                CheckBox { text: "한글(HWP) 문서를 자주 편집" }
            }
            Card {
                Layout.fillWidth: true
                Label2 { text: "이렇게 정했어요"; kind: "h2" }
                Label2 {
                    Layout.fillWidth: true
                    font.pixelSize: 13
                    color: Theme.ink2
                    lineHeight: 1.4
                    text: "성능·효율·반응성 점수를 용도별 가중치로 섞은 값(가중 기하평균)으로 줄을 세워요. 차이가 3 % 안이면 측정 오차로 보고 공동 순위로 둬요. 같은 하드웨어·같은 프로필·같은 전원의 결과만 넣었어요."
                }
                Repeater {
                    model: rec.notes || []
                    delegate: Label2 {
                        required property string modelData
                        Layout.fillWidth: true
                        font.pixelSize: 13
                        color: Theme.warn
                        text: modelData === "partial" ? "일부 OS는 전력 센서 없이 측정돼 효율이 부분 점수예요. 배터리 순위는 참고만 하세요."
                            : modelData === "few" ? "3회 미만으로 잰 OS가 있어요. OS마다 3번 재면 순위가 더 믿을 만해져요."
                            : "OS마다 전력을 다른 방법으로 쟀어요. 효율 비교는 조심해서 보세요."
                    }
                }
            }
        }
    }
    Item { Layout.preferredHeight: 24 }
}
