import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    signal goRun()
    readonly property var r: Backend.result
    readonly property bool has: r && r.run !== undefined
    readonly property bool stress: has && r.run.profile === "stress"
    function test(id) {
        if (!has) return null
        for (var i = 0; i < r.tests.length; ++i) if (r.tests[i].id === id) return r.tests[i]
        return null
    }
    function extra(id, key) { var t = test(id); return t && t.extra ? t.extra[key] : undefined }

    title: has ? (r.system.os.pretty_name + (r.run.label ? " · " + r.run.label : "")) : "결과"
    subtitle: has ? [Theme.date(r.run.started_at) + " UTC", Theme.profileName(r.run.profile),
                     Math.round(r.run.duration_s / 60) + "분", Theme.powerName(r.system.power.source),
                     r.run.frontend === "gui-quiet" ? "앱에서 측정 (조용한 측정)" : r.run.frontend === "gui-live" ? "앱에서 측정 (실시간 그래프)" : r.run.frontend === "gui" ? "앱 안에서 측정" : "명령줄에서 측정"].join("  ·  ") : ""

    // ----------------------------------------------------------- empty
    Card {
        visible: !root.has
        Layout.fillWidth: true
        Label2 { text: "아직 결과가 없어요"; kind: "h2" }
        Label2 { text: "측정을 한 번 하면 여기에 성능·효율·반응성 점수가 나와요."; kind: "small"; font.pixelSize: 14 }
        TButton { primary: true; text: "측정하러 가기"; onClicked: root.goRun() }
    }

    // ----------------------------------------------------------- chips
    Flow {
        visible: root.has
        Layout.fillWidth: true
        spacing: 8
        Chip { text: root.has ? r.system.hardware.cpu.model + " · " + r.system.hardware.cpu.logical_cores + "스레드" : "" }
        Chip { visible: root.has && !!r.system.os.desktop; text: root.has ? (r.system.os.desktop || "") + (r.system.os.session_type ? " · " + r.system.os.session_type : "") : "" }
        Chip { text: root.has ? "전원 모드 " + Theme.modeName(r.system.power.mode.name) + " · " + Theme.powerName(r.system.power.source) : "" }
        Chip { text: root.has ? "전력 센서 " + (r.system.sensors.power.available ? r.system.sensors.power.method : "없음") : "" }
        Chip {
            visible: root.has && r.conditions.background_cpu_percent !== undefined && r.conditions.background_cpu_percent !== null
            tone: root.has && r.conditions.background_cpu_percent > 5 ? "warn" : "good"
            text: root.has ? "시작 전 배경 CPU " + Theme.num(r.conditions.background_cpu_percent || 0) + " %" : ""
        }
    }
    Repeater {
        model: root.has ? r.conditions.warnings : []
        delegate: Rectangle {
            required property var modelData
            Layout.fillWidth: true
            implicitHeight: wt.implicitHeight + 20
            radius: 10
            color: Theme.warnBg
            border.color: "#F5D3A8"
            Text { id: wt; x: 14; y: 10; width: parent.width - 28; wrapMode: Text.Wrap; color: Theme.warn; font.pixelSize: 13; text: Theme.warnKo(modelData) }
        }
    }

    // ----------------------------------------------------------- scores
    GridLayout {
        visible: root.has && !root.stress
        Layout.fillWidth: true
        columns: 3
        columnSpacing: Theme.gap
        Repeater {
            model: ["performance", "efficiency", "responsiveness"]
            delegate: Card {
                required property string modelData
                readonly property var sc: root.has && r.scores[modelData] ? r.scores[modelData] : ({})
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                RowLayout {
                    Layout.fillWidth: true
                    Rectangle { width: 10; height: 10; radius: 3; color: Theme.catColor(modelData) }
                    Label2 { text: Theme.catName(modelData); font.bold: true; font.pixelSize: 15; Layout.fillWidth: true }
                    Label2 { text: (sc.tests_used || 0) + "/" + (sc.tests_total || 0) + " 테스트"; kind: "small" }
                }
                Label2 { text: Theme.score(sc.value); kind: "bignum" }
                ScoreBar { Layout.fillWidth: true; value: sc.value || 0; color: Theme.catColor(modelData) }
                RowLayout {
                    Layout.fillWidth: true
                    Label2 { text: "0"; kind: "small" }
                    Item { Layout.fillWidth: true }
                    Label2 { text: "기준 1000"; kind: "small" }
                    Item { Layout.fillWidth: true }
                    Label2 { text: "2000"; kind: "small" }
                }
                Label2 {
                    Layout.fillWidth: true
                    font.pixelSize: 13
                    color: Theme.ink2
                    text: modelData === "performance" ? "최고성능 " + Theme.score(sc.peak)
                        : modelData === "efficiency" ? (sc.power_based ? "전력 포함 측정" : "부분 점수: 전력 센서 없이 측정")
                        : "낮은 지연일수록 높은 점수"
                }
            }
        }
    }

    // ----------------------------------------------------------- stress summary
    Card {
        visible: root.stress
        Layout.fillWidth: true
        Label2 { text: "고부하 스트레스 " + (root.has && r.run.stress_s ? Math.round(r.run.stress_s / 60) + "분" : ""); kind: "h2" }
        GridLayout {
            Layout.fillWidth: true
            columns: 4
            columnSpacing: 24
            rowSpacing: 14
            Repeater {
                model: [
                    { n: "계산 오류", v: root.test("stress.errors") && root.test("stress.errors").value !== null ? (root.test("stress.errors").value === 0 ? "0 (안정)" : root.test("stress.errors").value + " (불안정)") : "-" },
                    { n: "유지율", v: root.test("stress.retention") ? Theme.num(root.test("stress.retention").value) + " %" : "-" },
                    { n: "스로틀 시작", v: root.extra("stress.retention", "throttle_after_s") ? root.extra("stress.retention", "throttle_after_s") + " 초" : "없음" },
                    { n: "안정 클럭", v: root.extra("stress.retention", "steady_freq_mhz") ? Math.round(root.extra("stress.retention", "steady_freq_mhz")) + " MHz" : "-" },
                    { n: "안정 / 최고 온도", v: (root.extra("stress.retention", "steady_temp_c") ? Math.round(root.extra("stress.retention", "steady_temp_c")) : "-") + " / " + (root.extra("stress.retention", "max_temp_c") ? Math.round(root.extra("stress.retention", "max_temp_c")) : "-") + " °C" },
                    { n: "안정 전력", v: root.extra("stress.retention", "steady_power_w") ? Theme.num(root.extra("stress.retention", "steady_power_w")) + " W" : "-" },
                    { n: "부하 중 지연 p99", v: root.test("stress.latency_p99") && root.test("stress.latency_p99").value ? Math.round(root.test("stress.latency_p99").value) + " µs" : "-" }
                ]
                delegate: ColumnLayout {
                    required property var modelData
                    Layout.fillWidth: true
                    spacing: 2
                    Label2 { text: modelData.v; kind: "num" }
                    Label2 { text: modelData.n; kind: "small" }
                }
            }
        }
    }

    // ----------------------------------------------------------- tests + sustained
    RowLayout {
        visible: root.has
        Layout.fillWidth: true
        spacing: Theme.gap
        Card {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            Layout.preferredWidth: 600
            RowLayout {
                Layout.fillWidth: true
                Label2 { text: "테스트별 결과"; kind: "h2"; Layout.fillWidth: true }
                Label2 { text: "막대 = 점수, 가운데 선 = 기준 1000"; kind: "small" }
            }
            Repeater {
                model: root.has ? r.tests : []
                delegate: Item {
                    required property var modelData
                    Layout.fillWidth: true
                    implicitHeight: 36
                    Rectangle { width: parent.width; height: 1; color: Theme.lineSoft }
                    RowLayout {
                        anchors.fill: parent
                        spacing: 12
                        Rectangle { width: 8; height: 8; radius: 2; color: Theme.catColor(modelData.category) }
                        Label2 { text: Theme.testName(modelData.id); Layout.preferredWidth: 170; elide: Text.ElideRight; wrapMode: Text.NoWrap }
                        Label2 {
                            Layout.preferredWidth: 130
                            horizontalAlignment: Text.AlignRight
                            font.bold: modelData.status === "ok"
                            color: modelData.status === "ok" ? Theme.ink : Theme.muted
                            text: modelData.status === "ok" ? Theme.num(modelData.value) + " " + Theme.unit(modelData.unit)
                                                            : (modelData.status === "skipped" ? "건너뜀" : "실패")
                        }
                        ScoreBar {
                            Layout.fillWidth: true
                            thickness: 6
                            value: modelData.score || 0
                            color: Theme.catColor(modelData.category)
                            visible: modelData.status === "ok" && modelData.category !== "stress"
                        }
                        Label2 { Layout.preferredWidth: 52; horizontalAlignment: Text.AlignRight; text: modelData.category === "stress" ? "" : Theme.score(modelData.score); color: Theme.ink2 }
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
                id: sust
                readonly property var t: root.test(root.stress ? "stress.retention" : "eff.sustained_retention")
                visible: t !== null && t.traces !== undefined
                Layout.fillWidth: true
                RowLayout {
                    Layout.fillWidth: true
                    Label2 { text: root.stress ? "스트레스 중 변화" : "지속 부하"; kind: "h2"; Layout.fillWidth: true }
                    Label2 { text: sust.t ? Math.round(sust.t.duration_s) + "초" : ""; kind: "small" }
                }
                Sparkline {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 140
                    values: sust.t && sust.t.traces ? (sust.t.traces.throughput_mops || sust.t.samples) : []
                    values2: sust.t && sust.t.traces && sust.t.traces.temp_c ? sust.t.traces.temp_c : []
                    color: Theme.perf
                    color2: Theme.resp
                }
                RowLayout {
                    spacing: 16
                    RowLayout { spacing: 6; Rectangle { width: 16; height: 3; color: Theme.perf } Label2 { text: "처리량"; kind: "small" } }
                    RowLayout { spacing: 6; Rectangle { width: 16; height: 3; color: Theme.resp } Label2 { text: "CPU 온도"; kind: "small" } }
                }
                GridLayout {
                    Layout.fillWidth: true
                    columns: 3
                    Repeater {
                        model: [
                            { n: "유지율", v: sust.t ? Theme.num(sust.t.value) + " %" : "-" },
                            { n: "최고 온도", v: sust.t && sust.t.extra.max_temp_c ? Math.round(sust.t.extra.max_temp_c) + " °C" : "-" },
                            { n: "평균 전력", v: sust.t && sust.t.extra.avg_power_w ? Theme.num(sust.t.extra.avg_power_w) + " W" : "-" }
                        ]
                        delegate: ColumnLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            spacing: 0
                            Label2 { text: modelData.v; kind: "num"; Layout.fillWidth: true }
                            Label2 { text: modelData.n; kind: "small" }
                        }
                    }
                }
            }
            Card {
                visible: root.has
                Layout.fillWidth: true
                Label2 { text: "측정 조건"; kind: "h2" }
                Label2 {
                    Layout.fillWidth: true
                    font.pixelSize: 13
                    color: Theme.ink2
                    lineHeight: 1.4
                    text: root.has ? ("작업 폴더 " + r.run.work_dir + " · " + (root.extra("fs.small_files", "filesystem") || "-") +
                                     "\n업데이트 표시 " + r.system.os.update_marker +
                                     "\n빌드 " + r.tool.compiler + " · Tenbin " + r.tool.version +
                                     "\n하드웨어 지문 " + r.system.hardware.fingerprint) : ""
                }
                Label2 { Layout.fillWidth: true; text: Backend.resultPath; kind: "small"; elide: Text.ElideMiddle; wrapMode: Text.NoWrap }
            }
        }
    }
    Item { Layout.preferredHeight: 24 }
}
