import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi
import Tenbin.Backend

Page {
    id: root
    property bool active: false
    onActiveChanged: if (active) Backend.loadHardware()
    readonly property var h: Backend.hardware
    readonly property bool has: h.cpu !== undefined
    function v(x) { return x === undefined || x === null || x === "" ? "-" : x }
    function caches() {
        if (!has || !h.cpu.caches) return "-"
        return h.cpu.caches.map(function (c) {
            var label = "L" + c.level + (c.type === "data" ? "d" : c.type === "instruction" ? "i" : "")
            var size = c.size_kb >= 1024 ? (c.size_kb / 1024) + " MB" : c.size_kb + " KB"
            return label + " " + (c.count > 1 ? c.count + " × " : "") + size
        }).join(",  ")
    }

    title: "하드웨어"
    subtitle: "CPU-Z처럼 이 PC의 부품 정보를 보여 줘요 · 시리얼 번호는 읽지 않아요"

    component Row2: RowLayout {
        property string k
        property string val
        Layout.fillWidth: true
        spacing: 12
        Label2 { text: parent.k; kind: "small"; font.pixelSize: 13; Layout.preferredWidth: 110 }
        Label2 { text: parent.val; Layout.fillWidth: true; font.pixelSize: 14 }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.gap
        Card {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            Label2 { text: "CPU"; kind: "h2" }
            Row2 { k: "이름"; val: root.has ? root.v(root.h.cpu.name) : "-" }
            Row2 { k: "제조사"; val: root.has ? root.v(root.h.cpu.vendor) + "   family " + root.v(root.h.cpu.family) + " · model " + root.v(root.h.cpu.model_id) + " · stepping " + root.v(root.h.cpu.stepping) : "-" }
            Row2 { k: "코어"; val: root.has ? root.v(root.h.cpu.cores) + "코어 / " + root.v(root.h.cpu.threads) + "스레드" + (root.h.cpu.socket ? "   소켓 " + root.h.cpu.socket : "") : "-" }
            Row2 { k: "클럭"; val: root.has ? "최대 " + (root.h.cpu.max_mhz ? Math.round(root.h.cpu.max_mhz) : "-") + " MHz   지금 " + (root.h.cpu.current_mhz ? Math.round(root.h.cpu.current_mhz) : "-") + " MHz" : "-" }
            Row2 { k: "캐시"; val: root.caches() }
            Row2 { k: "명령어"; val: root.has && root.h.cpu.features ? root.h.cpu.features.join(" ") + "   [" + root.h.cpu.isa_level + "]" : "-" }
            Row2 { k: "마이크로코드"; val: root.has ? root.v(root.h.cpu.microcode) : "-" }
        }
        ColumnLayout {
            Layout.fillWidth: true
            Layout.alignment: Qt.AlignTop
            spacing: Theme.gap
            Card {
                Layout.fillWidth: true
                Label2 { text: "보드 · BIOS"; kind: "h2" }
                Row2 { k: "시스템"; val: root.has && root.h.system ? root.v(root.h.system.vendor) + " " + root.v(root.h.system.product) : "-" }
                Row2 { k: "메인보드"; val: root.has && root.h.board ? root.v(root.h.board.vendor) + " " + root.v(root.h.board.name) : "-" }
                Row2 { k: "BIOS"; val: root.has && root.h.bios ? root.v(root.h.bios.vendor) + " " + root.v(root.h.bios.version) + "   " + root.v(root.h.bios.date) : "-" }
            }
            Card {
                Layout.fillWidth: true
                Label2 { text: "GPU"; kind: "h2" }
                Repeater {
                    model: root.has ? root.h.gpus : []
                    delegate: Label2 { required property var modelData; Layout.fillWidth: true; text: modelData.name + (modelData.driver ? "   [" + modelData.driver + "]" : "") }
                }
            }
        }
    }

    Card {
        Layout.fillWidth: true
        Label2 { text: "메모리"; kind: "h2" }
        Row2 { k: "전체"; val: root.has && root.h.memory.total_bytes ? (root.h.memory.total_bytes / 1073741824).toFixed(1) + " GiB 사용 가능" : "-" }
        Row2 { k: "슬롯"; val: root.has ? root.v(root.h.memory.slots_used) + " 사용 / " + root.v(root.h.memory.slots_total) : "-" }
        Repeater {
            model: root.has ? root.h.memory.modules : []
            delegate: Row2 {
                required property var modelData
                k: root.v(modelData.locator) + (modelData.bank ? " (" + modelData.bank + ")" : "")
                val: (modelData.size_mb / 1024) + " GiB " + root.v(modelData.type) + "   " + root.v(modelData.speed_mts) + " MT/s (실행 " + root.v(modelData.configured_mts) + ")   " + root.v(modelData.manufacturer) + " " + root.v(modelData.part_number)
            }
        }
        Label2 {
            visible: root.has && root.h.memory.modules.length === 0
            Layout.fillWidth: true
            kind: "small"
            font.pixelSize: 13
            text: root.has && root.h.smbios && root.h.smbios.note
                  ? (root.h.smbios.note.indexOf("root") >= 0
                     ? "Linux에서는 메모리 모듈 정보를 root만 읽을 수 있어요. 터미널에서 sudo ./tenbin hwinfo 로 볼 수 있어요."
                     : "이 PC는 메모리 모듈 정보(SMBIOS)를 제공하지 않아요.")
                  : ""
        }
    }

    Card {
        Layout.fillWidth: true
        Label2 { text: "저장장치"; kind: "h2" }
        Repeater {
            model: root.has ? root.h.storage : []
            delegate: Row2 {
                required property var modelData
                k: modelData.kind === "nvme-ssd" ? "NVMe SSD" : modelData.kind === "hdd" ? "HDD" : "SSD"
                val: modelData.model + "   " + (modelData.size_bytes ? Math.round(modelData.size_bytes / 1e9) + " GB" : "") + "   " + modelData.bus
            }
        }
    }
    Label2 { kind: "small"; text: "읽지 않는 것: 전압, 메모리 타이밍(SPD), CPU 코드네임 — 커널 드라이버가 필요해요." }
    Item { Layout.preferredHeight: 24 }
}
