pragma Singleton
import QtQuick

// Colours, sizes and Korean names shared by every screen (see the design canvas).
QtObject {
    readonly property color bg: "#EEF0F3"
    readonly property color card: "#FFFFFF"
    readonly property color line: "#E2E5EA"
    readonly property color lineSoft: "#F0F1F4"
    readonly property color ink: "#15171C"
    readonly property color ink2: "#3E4450"
    readonly property color muted: "#5B6270"
    readonly property color faint: "#8C93A1"
    readonly property color side: "#15171C"
    readonly property color sideActive: "#262A33"
    readonly property color sideText: "#C9CDD6"
    readonly property color perf: "#2F5FD0"
    readonly property color eff: "#0E7C66"
    readonly property color resp: "#D9692F"
    readonly property color osA: "#9AA3B2"
    readonly property color osB: "#5B47C6"
    readonly property color good: "#0B5A3E"
    readonly property color goodBg: "#E3F4EC"
    readonly property color warn: "#7A3E00"
    readonly property color warnBg: "#FFF4E5"
    readonly property color danger: "#9B2C1F"

    readonly property int radius: 16
    readonly property int gap: 16

    function catColor(c) {
        return c === "performance" ? perf : c === "efficiency" ? eff : c === "responsiveness" ? resp : faint
    }
    function catName(c) {
        return c === "performance" ? "성능" : c === "efficiency" ? "효율"
             : c === "responsiveness" ? "반응성" : c === "stress" ? "스트레스" : c
    }
    readonly property var testNames: ({
        "cpu.int.single": "정수 · 1 스레드",
        "cpu.int.multi": "정수 · 전체 스레드",
        "cpu.float.single": "실수 · 1 스레드",
        "cpu.float.multi": "실수 · 전체 스레드",
        "mem.bandwidth": "메모리 대역폭",
        "mem.latency": "메모리 지연",
        "mem.page_fault": "새 메모리 첫 접근",
        "fs.small_files": "작은 파일",
        "fs.seq_write": "순차 쓰기",
        "resp.timer_sleep": "1 ms 대기 정확도",
        "resp.wake_under_load": "부하 중 깨어남 (p95)",
        "resp.thread_pingpong": "스레드 핑퐁",
        "resp.thread_spawn": "스레드 시작",
        "resp.process_spawn": "프로세스 시작",
        "eff.idle_cpu": "유휴 CPU",
        "eff.idle_power": "유휴 전력",
        "eff.sustained_retention": "지속 부하 유지율",
        "eff.work_per_joule": "줄당 작업량",
        "stress.retention": "스트레스 유지율",
        "stress.errors": "계산 오류",
        "stress.latency_p99": "부하 중 지연 (p99)",
        "stress.work_per_joule": "스트레스 줄당 작업량"
    })
    function testName(id) { return testNames[id] !== undefined ? testNames[id] : id }
    function unit(u) { return u === "us" ? "µs" : u }
    function powerName(p) { return p === "battery" ? "배터리" : p === "ac" ? "AC 전원" : "알 수 없음" }
    function modeName(m) {
        return m === "power-saver" ? "절전" : m === "balanced" ? "균형" : m === "performance" ? "성능" : "알 수 없음"
    }
    function presetName(id) {
        return id === "balanced" ? "일상 · 균형" : id === "performance" ? "작업 · 게임"
             : id === "battery" ? "배터리 오래" : id === "responsive" ? "빠릿함 우선" : id
    }
    function profileName(p) {
        return p === "quick" ? "빠르게 (약 2분)" : p === "standard" ? "표준 (약 8분)"
             : p === "full" ? "정밀 (약 25분)" : p === "stress" ? "고부하 스트레스" : p
    }
    // Compact number like the CLI: 1,234 / 98.4 / 7.35 / 0.251
    function num(v) {
        if (v === undefined || v === null || v < 0 && v === -1) return "-"
        var a = Math.abs(v)
        if (Number.isInteger(v) && a >= 1000) return v.toLocaleString(Qt.locale("en_US"), "f", 0)
        if (a >= 1000) return v.toLocaleString(Qt.locale("en_US"), "f", 0)
        if (a >= 100) return v.toFixed(1)
        if (a >= 10) return v.toFixed(2)
        return v.toFixed(3)
    }
    function score(v) { return (v === undefined || v === null || v < 0) ? "-" : Math.round(v).toLocaleString(Qt.locale("en_US"), "f", 0) }
    function date(iso) { return iso ? iso.replace("T", " ").substring(0, 16) : "-" }
}
