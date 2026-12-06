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
    // Engine messages are English; show the common ones in Korean.
    function warnKo(w) {
        var m
        if ((m = /^unsteady results: (.*)\. Plug in AC/.exec(w)))
            return "측정값이 흔들렸어요: " + m[1].replace(/([a-z]+\.[a-z_.0-9]+)/g, function (id) { return testName(id) })
                   + ". 충전기를 연결하고 다른 프로그램을 닫은 뒤 다시 재고, 3회 중간값으로 비교하세요."
        if (w.indexOf("running on battery") === 0) return "배터리로 측정했어요. OS의 배터리 정책 때문에 성능이 낮게 나올 수 있어요."
        if ((m = /^background CPU use was ([0-9.]+) %/.exec(w)))
            return "시작 전 배경 CPU 사용률이 " + m[1] + " %였어요. 다른 프로그램을 닫고 업데이트·색인이 끝난 뒤 다시 재세요."
        if ((m = /^the computer slept for about ([0-9]+) s/.exec(w)))
            return "측정 중 약 " + m[1] + "초 동안 절전에 들어갔어요. 이 결과는 쓰지 말고 다시 재세요."
        if ((m = /^run was stopped after ([0-9]+) of ([0-9]+) tests/.exec(w)))
            return "측정을 " + m[2] + "개 중 " + m[1] + "개에서 멈췄어요."
        if (w.indexOf("one run came from the GUI") === 0) return "한쪽은 앱, 한쪽은 명령줄에서 쟀어요. 앱이 약간의 부하를 줘요."
        if (w.indexOf("both hardware and OS changed") === 0) return "하드웨어와 OS가 둘 다 달라 차이의 원인을 가를 수 없어요."
        if (w.indexOf("different profiles") === 0) return "측정 프로필이 달라요: " + w.substring(19)
        if (w.indexOf("built with different compilers") === 0) return "다른 컴파일러로 빌드한 Tenbin이에요. CPU 처리량은 컴파일러 영향도 받아요."
        if (w.indexOf("different Tenbin versions") === 0) return "Tenbin 버전이 달라요" + w.substring(25)
        return w
    }
    function logKo(line) {
        var m
        if ((m = /^measuring idle for ([0-9]+) s/.exec(line))) return "유휴 상태 측정 중 (" + m[1] + "초) — 만지지 마세요"
        if ((m = /^sustained all-core load for ([0-9]+) s/.exec(line))) return "전체 코어 지속 부하 " + m[1] + "초"
        if ((m = /^stress: mixed all-core load for ([0-9]+) s/.exec(line))) return "혼합 고부하 " + m[1] + "초 (계산 결과 검증 중)"
        if ((m = /^([0-9]+) min, ([0-9]+) errors/.exec(line))) return m[1] + "분 경과 · 계산 오류 " + m[2] + "개"
        if (line.indexOf("keeping the computer awake") === 0) return "측정하는 동안 절전과 화면 꺼짐을 막고 있어요"
        return line
    }
    function date(iso) { return iso ? iso.replace("T", " ").substring(0, 16) : "-" }
}
