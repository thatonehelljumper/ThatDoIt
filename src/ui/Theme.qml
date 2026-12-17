pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property color accentColor: "#5856d6"

    readonly property color window: dark ? "#111318" : "#f4f5f7"
    readonly property color surface: dark ? "#1a1d24" : "#ffffff"
    readonly property color surfaceMuted: dark ? "#242832" : "#f0f2f6"
    readonly property color sidebar: dark ? "#161920" : "#eceef2"
    readonly property color border: dark ? "#333946" : "#dfe2e8"
    readonly property color text: dark ? "#e8eaf0" : "#20242c"
    readonly property color textMuted: dark ? "#a2a9b6" : "#5f6876"
    readonly property color textFaint: dark ? "#7b8493" : "#7d8694"
    readonly property color accent: accentColor
    readonly property color accentHover: dark ? Qt.lighter(accent, 1.2) : Qt.darker(accent, 1.12)
    readonly property color accentSoft: mix(accent, surface, dark ? 0.22 : 0.11)
    readonly property color accentForeground: (0.299 * accent.r + 0.587 * accent.g + 0.114 * accent.b) > 0.45 ? "#171a21" : "#ffffff"
    readonly property color heroBackground: dark ? mix(accent, Qt.rgba(0, 0, 0, 1), 0.72) : accent
    readonly property color heroForeground: (0.299 * heroBackground.r + 0.587 * heroBackground.g + 0.114 * heroBackground.b) > 0.45 ? "#171a21" : "#ffffff"
    readonly property color success: dark ? "#4cc38a" : "#1f7550"
    readonly property color successSoft: mix(success, surface, dark ? 0.18 : 0.11)
    readonly property color danger: dark ? "#e56b78" : "#b3313d"
    readonly property color dangerSoft: mix(danger, surface, dark ? 0.2 : 0.1)
    readonly property color dangerForeground: dark ? "#171a21" : "#ffffff"
    readonly property int radiusSmall: 8
    readonly property int radius: 12
    readonly property int radiusLarge: 18
    readonly property int spacingSmall: 8
    readonly property int spacing: 16
    readonly property int spacingLarge: 24

    function mix(first, second, ratio) {
        return Qt.rgba(
            first.r * ratio + second.r * (1 - ratio),
            first.g * ratio + second.g * (1 - ratio),
            first.b * ratio + second.b * (1 - ratio),
            1)
    }

    function withAlpha(value, alpha) {
        return Qt.rgba(value.r, value.g, value.b, alpha)
    }
}
