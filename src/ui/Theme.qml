pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property color accentColor: "#5856d6"

    // Тачскрин обнаружен: на мобильных платформах выключаем подсветку по
    // зажатию и передаём активацию виджетов через чистый тап (AppTapHandler).
    readonly property bool isTouch: touchPointer !== null
    readonly property int touchSlop: 16
    // Активный сенсорный контакт (для кооперативного захвата свайпом меню).
    property PointerDevice touchPointer: null
    // Нижняя системная полоса Android (навигация) — под ней нужен фон окна.
    readonly property color systemBarsFill: dark ? window : surface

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
    readonly property color onAccent: accentForeground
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

    // Калибровка свайпа меню (все пороги и доводка — здесь).
    readonly property real swipeSlopDp: 10          // мёртвая зона до захвата
    readonly property real swipeCommitFraction: 0.4 // засчитать свайп: дистанция > 40%
    readonly property real swipeFlickDistanceDp: 25 // флик: дистанция > 25 dp...
    readonly property real swipeFlickVelocityDp: 400 // ...и скорость отрыва > 400 dp/с
    readonly property real swipeRubberExponent: 0.7 // резинка за пределами: offset = d^0.7
    readonly property int swipeSettleDuration: 250  // доводка с easing: 200–300 мс
    readonly property real swipeMaxDimOpacity: 0.4  // затемнение фона при открытии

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
