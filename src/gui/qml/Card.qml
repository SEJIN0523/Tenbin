import QtQuick
import QtQuick.Layouts
import TenbinUi

// White rounded panel; children are laid out in a column.
Rectangle {
    id: card
    default property alias content: col.data
    property int padding: 20
    property alias spacing: col.spacing
    color: Theme.card
    radius: Theme.radius
    border.color: Theme.line
    border.width: 1
    implicitHeight: col.implicitHeight + 2 * padding
    implicitWidth: col.implicitWidth + 2 * padding

    ColumnLayout {
        id: col
        x: card.padding
        y: card.padding
        width: card.width - 2 * card.padding
        spacing: 10
    }
}
