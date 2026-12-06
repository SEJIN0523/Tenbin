import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import TenbinUi

// Scrollable page with a title row. Put content as children.
ScrollView {
    id: pg
    default property alias content: body.data
    property string title
    property string subtitle
    property alias actions: actionRow.data
    clip: true
    contentWidth: availableWidth

    ColumnLayout {
        id: body
        width: Math.min(pg.availableWidth - 72, 1240)
        x: 36
        spacing: Theme.gap

        Item { Layout.preferredHeight: 12 }
        RowLayout {
            Layout.fillWidth: true
            spacing: 16
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4
                Label2 { text: pg.title; kind: "h1"; Layout.fillWidth: true }
                Label2 { text: pg.subtitle; kind: "small"; visible: text !== ""; Layout.fillWidth: true; font.pixelSize: 14 }
            }
            RowLayout { id: actionRow; spacing: 8 }
        }
    }
}
