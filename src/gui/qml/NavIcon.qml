import QtQuick

// Small line icons for the sidebar, drawn so no icon font is needed.
Canvas {
    property string kind: "run"
    property color color: "white"
    width: 18
    height: 18
    onColorChanged: requestPaint()
    onKindChanged: requestPaint()
    onPaint: {
        var c = getContext("2d")
        c.reset()
        c.strokeStyle = color
        c.fillStyle = color
        c.lineWidth = 1.8
        c.lineCap = "round"
        c.lineJoin = "round"
        c.beginPath()
        if (kind === "run") {
            c.moveTo(5, 3); c.lineTo(15, 9); c.lineTo(5, 15); c.closePath()
        } else if (kind === "result") {
            c.moveTo(3, 15); c.lineTo(3, 8); c.moveTo(8, 15); c.lineTo(8, 3)
            c.moveTo(13, 15); c.lineTo(13, 10); c.moveTo(1, 16); c.lineTo(17, 16)
        } else if (kind === "compare") {
            c.moveTo(9, 2); c.lineTo(9, 16); c.moveTo(3, 5); c.lineTo(15, 5)
            c.moveTo(3, 5); c.lineTo(1, 10); c.lineTo(5, 10); c.closePath()
            c.moveTo(15, 5); c.lineTo(13, 10); c.lineTo(17, 10); c.closePath()
        } else if (kind === "recommend") {
            var cx = 9, cy = 9.5
            for (var i = 0; i < 10; ++i) {
                var r = i % 2 === 0 ? 7.5 : 3.2
                var a = -Math.PI / 2 + i * Math.PI / 5
                var x = cx + r * Math.cos(a), y = cy + r * Math.sin(a)
                if (i === 0) c.moveTo(x, y); else c.lineTo(x, y)
            }
            c.closePath()
        } else if (kind === "history") {
            c.arc(9, 9, 7, 0, 2 * Math.PI); c.moveTo(9, 5); c.lineTo(9, 9); c.lineTo(12, 11)
        } else if (kind === "hardware") {
            c.rect(4, 4, 10, 10); c.moveTo(7, 1); c.lineTo(7, 4); c.moveTo(11, 1); c.lineTo(11, 4)
            c.moveTo(7, 14); c.lineTo(7, 17); c.moveTo(11, 14); c.lineTo(11, 17)
            c.moveTo(1, 7); c.lineTo(4, 7); c.moveTo(1, 11); c.lineTo(4, 11)
            c.moveTo(14, 7); c.lineTo(17, 7); c.moveTo(14, 11); c.lineTo(17, 11)
        }
        c.stroke()
    }
}
