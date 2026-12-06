import QtQuick
import TenbinUi

// Text with the app's colours; "kind" picks a preset size.
Text {
    property string kind: "body"   // h1 | h2 | body | small | num | bignum
    color: kind === "small" ? Theme.muted : Theme.ink
    font.pixelSize: kind === "h1" ? 26 : kind === "h2" ? 17 : kind === "small" ? 12
                  : kind === "bignum" ? 52 : kind === "num" ? 22 : 14
    font.weight: (kind === "h1" || kind === "h2" || kind === "num" || kind === "bignum") ? Font.Bold : Font.Normal
    wrapMode: Text.Wrap
}
