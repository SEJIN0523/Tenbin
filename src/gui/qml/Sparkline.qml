import QtQuick

// Line chart of one or two series. Values are scaled to the box.
Canvas {
    property var values: []
    property var values2: []
    property color color: "#2F5FD0"
    property color color2: "#D9692F"
    property real minValue: NaN
    property real maxValue: NaN
    property bool dashed2: true
    implicitHeight: 40
    onValuesChanged: requestPaint()
    onValues2Changed: requestPaint()
    onWidthChanged: requestPaint()
    function drawSeries(c, v, col, dash) {
        if (!v || v.length < 2) return
        var lo = isNaN(minValue) ? Math.min.apply(null, v) : minValue
        var hi = isNaN(maxValue) ? Math.max.apply(null, v) : maxValue
        if (hi - lo < 1e-9) { hi = lo + 1; lo = lo - 1 }
        c.strokeStyle = col
        c.lineWidth = 2
        if (c.setLineDash) c.setLineDash(dash ? [5, 4] : [])
        c.beginPath()
        for (var i = 0; i < v.length; ++i) {
            var x = i * (width - 2) / (v.length - 1) + 1
            var y = height - 3 - (v[i] - lo) / (hi - lo) * (height - 6)
            if (i === 0) c.moveTo(x, y); else c.lineTo(x, y)
        }
        c.stroke()
    }
    onPaint: {
        var c = getContext("2d")
        c.reset()
        drawSeries(c, values, color, false)
        drawSeries(c, values2, color2, dashed2)
    }
}
