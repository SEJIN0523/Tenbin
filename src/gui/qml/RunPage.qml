import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    signal openResult()
    signal minimizeRequested()
    signal restoreRequested()
    property string profile: "standard"
    property string tag: Backend.powerSource() === "battery" ? "battery" : "ac"
    property string message: ""
    property bool messageOk: true

    title: Backend.running ? "측정 중" + (labelField.text ? " · " + labelField.text : "") : "측정"
    subtitle: {
        var s = Backend.system
        var os = s.os ? s.os.pretty_name : ""
        var cpu = s.hardware && s.hardware.cpu ? s.hardware.cpu.model : ""
        var p = s.power ? Theme.powerName(s.power.source) + " · 전원 모드 " + Theme.modeName(s.power.mode.name) : ""
        return [os, cpu, p].filter(function (x) { return x }).join("  ·  ")
    }
    actions: [
        TButton {
            visible: Backend.running
            text: "측정 중단"
            textColor: Theme.danger
            onClicked: Backend.cancelRun()
        }
    ]

    Connections {
        target: Backend
        function onRunFinished(ok, msg) {
            root.restoreRequested()
            root.messageOk = ok
            root.message = ok ? "측정을 마쳤어요. 결과가 저장됐어요." : msg
            if (ok) root.openResult()
        }
    }

    // ------------------------------------------------------------------ setup
    ColumnLayout {
        visible: !Backend.running
        Layout.fillWidth: true
        spacing: Theme.gap

        Rectangle {
            visible: root.message !== ""
            Layout.fillWidth: true
            implicitHeight: msg.implicitHeight + 24
            radius: 12
            color: root.messageOk ? Theme.goodBg : Theme.warnBg
            Text { id: msg; x: 16; y: 12; width: parent.width - 32; wrapMode: Text.Wrap; text: root.message; color: root.messageOk ? Theme.good : Theme.warn }
        }

        Card {
            Layout.fillWidth: true
            Label2 { text: "어떻게 잴까요?"; kind: "h2" }
            Flow {
                Layout.fillWidth: true
                spacing: 8
                Repeater {
                    model: Backend.profiles
                    delegate: Segment {
                        required property var modelData
                        text: Theme.profileName(modelData.name)
                        selected: root.profile === modelData.name
                        onClicked: root.profile = modelData.name
                    }
                }
            }
            Label2 {
                Layout.fillWidth: true
                kind: "small"
                font.pixelSize: 13
                text: root.profile === "stress"
                      ? "모든 코어에 정수·실수·메모리 부하를 섞어 오래 줍니다. 계산이 틀리는지 검사하고, 스로틀 시점과 안정 상태의 클럭·온도·전력을 기록해요. 쿨러·메모리·BIOS를 바꿨을 때 쓰세요."
                      : root.profile === "quick" ? "짧게 시험해 볼 때. 비교용으로는 표준을 쓰세요."
                      : root.profile === "full" ? "반복을 늘리고 지속 부하를 10분 줍니다. 가장 정밀해요."
                      : "18개 테스트로 성능·효율·반응성을 잽니다. OS 비교의 기본이에요."
            }
            RowLayout {
                visible: root.profile === "stress"
                spacing: 10
                Label2 { text: "부하 시간" }
                SpinBox { id: minutes; from: 1; to: 120; value: 10; editable: true }
                Label2 { text: "분"; kind: "small" }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Card {
                Layout.fillWidth: true
                Layout.alignment: Qt.AlignTop
                Label2 { text: "이름표"; kind: "h2" }
                TextField {
                    id: labelField
                    Layout.fillWidth: true
                    placeholderText: "예: Hiyori, Windows 11, 새 쿨러"
                    font.pixelSize: 15
                    implicitHeight: 44
                    background: Rectangle { radius: 10; border.color: labelField.activeFocus ? Theme.perf : "#CDD2DA"; color: Theme.card }
                }
                Label2 { text: "전원 태그 (AC와 배터리 결과는 따로 비교돼요)"; kind: "small"; font.pixelSize: 13 }
                RowLayout {
                    spacing: 8
                    Segment { text: "AC 전원"; selected: root.tag === "ac"; onClicked: root.tag = "ac" }
                    Segment { text: "배터리"; selected: root.tag === "battery"; onClicked: root.tag = "battery" }
                }
            }
            Card {
                Layout.preferredWidth: 380
                Layout.alignment: Qt.AlignTop
                Label2 { text: "센서"; kind: "h2" }
                Repeater {
                    model: [
                        { k: "전력", ok: Backend.system.sensors.power.available,
                          v: Backend.system.sensors.power.available
                             ? (Backend.system.sensors.power.method === "battery" ? "배터리 방전율 (시스템 전체)" : "RAPL (CPU 패키지)")
                             : "없음 — 효율은 부분 점수" },
                        { k: "온도", ok: Backend.system.sensors.temperature.available,
                          v: Backend.system.sensors.temperature.available ? Backend.system.sensors.temperature.source : "없음" },
                        { k: "클럭", ok: Backend.system.sensors.frequency.available, v: Backend.system.sensors.frequency.available ? "있음" : "없음" }
                    ]
                    delegate: RowLayout {
                        required property var modelData
                        Layout.fillWidth: true
                        spacing: 10
                        Rectangle { width: 8; height: 8; radius: 4; color: modelData.ok ? Theme.eff : Theme.faint }
                        Label2 { text: modelData.k; Layout.preferredWidth: 40 }
                        Label2 { text: modelData.v; color: Theme.ink2; Layout.fillWidth: true; font.pixelSize: 13 }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Label2 { text: "측정하는 동안 이 창은"; kind: "h2" }
            CheckBox {
                id: liveBox
                text: "실시간 센서 그래프 보기 (화면을 계속 그려서 측정에 약간 영향, 결과에 기록돼요)"
                checked: false
            }
            CheckBox {
                id: minBox
                text: "측정이 시작되면 창 최소화 (끝나면 다시 열려요)"
                checked: false
            }
            Label2 {
                Layout.fillWidth: true
                kind: "small"
                font.pixelSize: 13
                text: Backend.separateProcess
                      ? "측정은 명령줄 tenbin과 똑같이 별도 프로그램이 해요. 기본은 '조용한 측정'이라 이 창은 테스트가 하나 끝날 때만 한 번 바뀌어요."
                      : "명령줄 tenbin 파일을 찾지 못해 앱 안에서 측정해요. tenbin-gui와 같은 폴더에 tenbin을 두면 더 정확해요."
            }
        }

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: tip.implicitHeight + 28
            radius: 14
            color: Theme.ink
            Text {
                id: tip
                x: 20; y: 14
                width: parent.width - 40
                wrapMode: Text.Wrap
                color: "#F2F3F5"
                font.pixelSize: 14
                lineHeight: 1.35
                text: "측정 중에는 마우스와 키보드를 만지지 마세요. 다른 프로그램은 닫고, 부팅 후 몇 분 기다린 뒤 시작하는 게 좋아요. 측정하는 동안 절전과 화면 꺼짐은 Tenbin이 막아요."
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Item { Layout.fillWidth: true }
            TButton {
                primary: true
                text: "측정 시작"
                implicitHeight: 52
                font.pixelSize: 16
                leftPadding: 32
                rightPadding: 32
                onClicked: {
                    root.message = ""
                    Backend.startRun(root.profile, labelField.text, root.tag, minutes.value, liveBox.checked)
                    if (minBox.checked) root.minimizeRequested()
                }
            }
        }
    }

    // ------------------------------------------------------------------ running
    ColumnLayout {
        visible: Backend.running
        Layout.fillWidth: true
        spacing: Theme.gap

        Rectangle {
            Layout.fillWidth: true
            implicitHeight: 48
            radius: 14
            color: Theme.ink
            Text {
                anchors.verticalCenter: parent.verticalCenter
                x: 20
                color: "#F2F3F5"
                text: "측정이 끝날 때까지 마우스와 키보드를 만지지 마세요."
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: Theme.gap
            Card {
                Layout.preferredWidth: 340
                Layout.fillHeight: true
                ProgressRing {
                    Layout.alignment: Qt.AlignHCenter
                    fraction: Backend.progressTotal > 0 ? Math.max(0, Backend.progressIndex - 1) / Backend.progressTotal : 0
                    centerText: Backend.progressIndex + "/" + Backend.progressTotal
                    subText: Theme.profileName(root.profile)
                }
                Label2 { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: Theme.catName(Backend.detail); kind: "small"; color: Theme.resp; font.bold: true; visible: ["performance", "efficiency", "responsiveness", "stress"].indexOf(Backend.detail) >= 0 }
                Label2 { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: Backend.phase.indexOf(".") > 0 ? Theme.testName(Backend.phase) : Backend.phase; kind: "h2" }
                Label2 { Layout.fillWidth: true; horizontalAlignment: Text.AlignHCenter; text: ["performance", "efficiency", "responsiveness", "stress"].indexOf(Backend.detail) >= 0 ? "" : Theme.logKo(Backend.detail); kind: "small"; font.pixelSize: 13 }
            }
            Card {
                visible: !Backend.liveEnabled
                Layout.fillWidth: true
                Layout.fillHeight: true
                Label2 { text: "조용한 측정 중"; kind: "h2" }
                Label2 {
                    Layout.fillWidth: true
                    color: Theme.ink2
                    lineHeight: 1.4
                    text: "측정에 영향을 주지 않으려고 이 창은 그리기를 멈췄어요. 실시간 그래프도 꺼 두었어요.\n테스트가 하나 끝날 때만 진행 상황이 한 번 바뀌어요. 끝나면 결과 화면이 자동으로 열려요."
                }
                Label2 {
                    Layout.fillWidth: true
                    kind: "small"
                    font.pixelSize: 13
                    text: "측정은 명령줄 tenbin과 같은 별도 프로그램이 하고 있어요."
                    visible: Backend.separateProcess
                }
            }
            GridLayout {
                visible: Backend.liveEnabled
                Layout.fillWidth: true
                columns: 2
                columnSpacing: Theme.gap
                rowSpacing: Theme.gap
                Repeater {
                    model: [
                        { n: "CPU 사용률", v: Backend.live.cpu !== undefined ? Math.round(Backend.live.cpu) + " %" : "-", t: Backend.live.cpuTrace, c: Theme.perf },
                        { n: "평균 클럭", v: Backend.live.freqMhz !== undefined ? (Backend.live.freqMhz / 1000).toFixed(2) + " GHz" : "-", t: [], c: Theme.perf },
                        { n: "CPU 온도", v: Backend.live.tempC !== undefined ? Math.round(Backend.live.tempC) + " °C" : "센서 없음", t: Backend.live.tempTrace, c: Theme.resp },
                        { n: "전력", v: Backend.live.powerW !== undefined ? Backend.live.powerW.toFixed(1) + " W" : "센서 없음", t: [], c: Theme.eff }
                    ]
                    delegate: Card {
                        required property var modelData
                        Layout.fillWidth: true
                        Label2 { text: modelData.n; kind: "small"; font.bold: true }
                        Label2 { text: modelData.v; kind: "num"; font.pixelSize: 30 }
                        Sparkline { Layout.fillWidth: true; Layout.preferredHeight: 36; values: modelData.t ? modelData.t : []; color: modelData.c; minValue: modelData.n === "CPU 사용률" ? 0 : NaN; maxValue: modelData.n === "CPU 사용률" ? 100 : NaN }
                    }
                }
            }
        }

        Card {
            Layout.fillWidth: true
            Label2 { text: "테스트"; kind: "h2" }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                columnSpacing: 28
                rowSpacing: 0
                Repeater {
                    model: Backend.steps
                    delegate: Rectangle {
                        required property var modelData
                        Layout.fillWidth: true
                        implicitHeight: 34
                        color: "transparent"
                        Rectangle { width: parent.width; height: 1; color: Theme.lineSoft }
                        RowLayout {
                            anchors.fill: parent
                            spacing: 10
                            Rectangle {
                                width: 12; height: 12; radius: 6
                                color: modelData.status === "done" ? Theme.eff : modelData.status === "now" ? Theme.resp
                                     : modelData.status === "todo" ? "transparent" : Theme.faint
                                border.color: modelData.status === "todo" ? "#C4C9D2" : "transparent"
                                border.width: 2
                            }
                            Label2 { text: Theme.testName(modelData.id); Layout.fillWidth: true; elide: Text.ElideRight; wrapMode: Text.NoWrap; color: modelData.status === "todo" ? Theme.muted : Theme.ink }
                            Label2 { text: modelData.value.replace(" us", " µs"); color: Theme.ink2; font.pixelSize: 13 }
                        }
                    }
                }
            }
        }
    }
    Item { Layout.preferredHeight: 24 }
}
