import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    property bool active: false
    property var groups: []
    property var cmp: ({})
    property int ia: 0
    property int ib: 1

    function reload() {
        groups = Backend.osGroups(pt.power)
        ia = 0
        ib = groups.length > 1 ? 1 : 0
        comboA.currentIndex = ia
        comboB.currentIndex = ib
        refresh()
    }
    function refresh() {
        cmp = groups.length > 1 && ia !== ib ? Backend.compare(groups[ia].key, groups[ib].key, pt.power) : ({})
    }
    onActiveChanged: if (active) reload()
    Connections { target: Backend; function onHistoryChanged() { if (root.active) root.reload() } }

    readonly property bool has: cmp.tests !== undefined
    title: "같은 PC, 다른 OS"
    subtitle: has ? "OS마다 최근 측정의 중간값 · " + cmp.profile + " 프로필 · " + Theme.powerName(pt.power) : "같은 하드웨어에서 잰 결과끼리 비교해요"
    actions: [ PowerToggle { id: pt; onPowerChanged: root.reload() } ]

    Card {
        visible: root.groups.length < 2
        Layout.fillWidth: true
        Label2 { text: "비교하려면 OS가 2개 이상 필요해요"; kind: "h2" }
        Label2 {
            Layout.fillWidth: true
            kind: "small"
            font.pixelSize: 14
            text: "이 PC에서 " + Theme.powerName(pt.power) + "으로 잰 OS: " + (root.groups.length ? root.groups.map(function (g) { return g.name + " (" + g.runs + "회)" }).join(", ") : "아직 없음") +
                  ".\n다른 OS로 부팅해서 측정하고 동기화하면 여기서 비교할 수 있어요."
        }
    }

    RowLayout {
        visible: root.groups.length >= 2
        Layout.fillWidth: true
        spacing: Theme.gap
        Card {
            Layout.fillWidth: true
            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                Rectangle { width: 14; height: 44; radius: 4; color: Theme.osA }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label2 { text: "A · 기준"; kind: "small"; font.bold: true }
                    ComboBox {
                        id: comboA
                        Layout.fillWidth: true
                        model: root.groups.map(function (g) { return g.name + "  (" + g.runs + "회)" })
                        onActivated: function (i) { root.ia = i; root.refresh() }
                    }
                }
            }
        }
        Card {
            Layout.fillWidth: true
            RowLayout {
                Layout.fillWidth: true
                spacing: 14
                Rectangle { width: 14; height: 44; radius: 4; color: Theme.osB }
                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4
                    Label2 { text: "B · 비교 대상"; kind: "small"; font.bold: true }
                    ComboBox {
                        id: comboB
                        Layout.fillWidth: true
                        model: root.groups.map(function (g) { return g.name + "  (" + g.runs + "회)" })
                        onActivated: function (i) { root.ib = i; root.refresh() }
                    }
                }
            }
        }
    }

    Flow {
        visible: root.has
        Layout.fillWidth: true
        spacing: 8
        Chip {
            tone: root.has && root.cmp.kind === "os" ? "good" : "warn"
            text: !root.has ? "" : root.cmp.kind === "os" ? "같은 하드웨어 · OS 비교" : root.cmp.kind === "hardware" ? "하드웨어가 바뀜"
                 : root.cmp.kind === "update" ? "같은 OS 업데이트 전후" : root.cmp.kind === "mixed" ? "하드웨어와 OS가 둘 다 다름" : root.cmp.kind
        }
        Repeater {
            model: root.has ? root.cmp.warnings : []
            delegate: Chip { required property var modelData; tone: "warn"; text: Theme.warnKo(modelData) }
        }
    }

    GridLayout {
        visible: root.has
        Layout.fillWidth: true
        columns: 3
        columnSpacing: Theme.gap
        Repeater {
            model: ["performance", "efficiency", "responsiveness"]
            delegate: Card {
                required property string modelData
                readonly property real a: root.has && root.cmp.scores[modelData].base ? root.cmp.scores[modelData].base : 0
                readonly property real b: root.has && root.cmp.scores[modelData].other ? root.cmp.scores[modelData].other : 0
                readonly property real change: a > 0 ? (b - a) / a * 100 : 0
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    Label2 { text: Theme.catName(modelData); font.bold: true; font.pixelSize: 15; Layout.fillWidth: true }
                    Label2 {
                        text: a > 0 && b > 0 ? (Math.abs(change) < 3 ? "비슷함" : (change > 0 ? "B +" : "A +") + Math.abs(Math.round(change > 0 ? change : (a - b) / b * 100)) + " %") : "-"
                        color: change > 3 ? "#3A2B99" : Theme.ink2
                        font.bold: true
                    }
                }
                ScaleBeam {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 70
                    tilt: a > 0 && b > 0 ? Math.log(b / a) / Math.log(2) * 10 : 0
                }
                RowLayout {
                    Layout.fillWidth: true
                    ColumnLayout { spacing: 0; Label2 { text: Theme.score(a); kind: "num"; font.pixelSize: 28; color: Theme.muted } Label2 { text: "A"; kind: "small" } }
                    Item { Layout.fillWidth: true }
                    ColumnLayout { spacing: 0; Label2 { Layout.alignment: Qt.AlignRight; text: Theme.score(b); kind: "num"; font.pixelSize: 28; color: "#3A2B99" } Label2 { Layout.alignment: Qt.AlignRight; text: "B"; kind: "small" } }
                }
            }
        }
    }

    Card {
        visible: root.has
        Layout.fillWidth: true
        RowLayout {
            Layout.fillWidth: true
            Label2 { text: "테스트별 차이"; kind: "h2"; Layout.fillWidth: true }
            Label2 { text: "왼쪽 = A가 나음 · 오른쪽 = B가 나음 · 회색 = 측정 오차 범위 안"; kind: "small" }
        }
        Repeater {
            model: root.has ? root.cmp.tests : []
            delegate: Item {
                required property var modelData
                readonly property real ratio: modelData.base > 0 && modelData.other > 0
                                              ? (modelData.higher ? modelData.other / modelData.base : modelData.base / modelData.other) : 1
                readonly property real w: Math.min(1, Math.abs(Math.log(ratio) / Math.log(2)) * 0.34)
                readonly property bool same: modelData.verdict === "same"
                visible: modelData.category !== "stress"
                Layout.fillWidth: true
                implicitHeight: visible ? 34 : 0
                Rectangle { width: parent.width; height: 1; color: Theme.lineSoft }
                RowLayout {
                    anchors.fill: parent
                    spacing: 12
                    Label2 { text: Theme.testName(modelData.id); Layout.preferredWidth: 160; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                    Label2 { text: modelData.base !== undefined && modelData.base !== null ? Theme.num(modelData.base) : "-"; Layout.preferredWidth: 80; horizontalAlignment: Text.AlignRight; color: Theme.muted }
                    Item {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 14
                        Rectangle {
                            visible: ratio < 1
                            height: 14; radius: 3
                            width: parent.width / 2 * w
                            x: parent.width / 2 - width
                            color: same ? "#D5D9E0" : Theme.osA
                        }
                        Rectangle {
                            visible: ratio >= 1
                            height: 14; radius: 3
                            width: parent.width / 2 * w
                            x: parent.width / 2
                            color: same ? "#D5D9E0" : Theme.osB
                        }
                        Rectangle { x: parent.width / 2 - 1; width: 2; height: 14; color: Theme.ink }
                    }
                    Label2 { text: (modelData.other !== undefined && modelData.other !== null ? Theme.num(modelData.other) : "-") + " " + Theme.unit(modelData.unit); Layout.preferredWidth: 120; font.bold: true }
                    Label2 {
                        Layout.preferredWidth: 70
                        horizontalAlignment: Text.AlignRight
                        font.bold: true
                        color: same ? Theme.muted : (modelData.verdict === "better" ? "#3A2B99" : Theme.ink2)
                        text: same ? "≈" : (modelData.change_percent > 0 ? "+" : "") + Math.round(modelData.change_percent || 0) + " %"
                    }
                }
            }
        }
        Label2 {
            Layout.fillWidth: true
            font.pixelSize: 13
            color: Theme.ink2
            text: root.has ? "B가 A보다 " + root.cmp.summary.better + "개 나음, " + root.cmp.summary.worse + "개 못함, " + root.cmp.summary.same + "개는 오차 범위 안. 막대 길이는 차이의 배수(로그 눈금)." : ""
        }
    }
    Item { Layout.preferredHeight: 24 }
}
