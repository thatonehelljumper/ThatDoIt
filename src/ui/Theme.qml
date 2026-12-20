pragma Singleton
import QtQuick

QtObject {
    property bool dark: false
    property color accentColor: "#4b3f8f"

    // Тачскрин обнаружен: на мобильных платформах выключаем подсветку по
    // зажатию, а поля и списки активируются чистым тапом (AppTapHandler).
    readonly property bool isTouch: touchPointer !== null
    readonly property int touchSlop: 16
    // Активный сенсорный контакт (для кооперативного захвата свайпом меню).
    property PointerDevice touchPointer: null
    // Нижняя системная полоса Android (навигация) — под ней нужен фон окна.
    readonly property color systemBarsFill: dark ? window : surface

    readonly property color window: dark ? "#0f1116" : "#eef0f4"
    readonly property color surface: dark ? "#181b22" : "#ffffff"
    readonly property color surfaceMuted: dark ? "#232730" : "#e9ecf1"
    readonly property color sidebar: dark ? "#14171d" : "#e6e9ef"
    readonly property color border: dark ? "#363d4b" : "#d6dae2"
    readonly property color text: dark ? "#eceef3" : "#191d24"
    readonly property color textMuted: dark ? "#a6adba" : "#525b68"
    readonly property color textFaint: dark ? "#858e9d" : "#6e7785"
    readonly property color accent: accentColor
    readonly property color accentHover: dark ? Qt.lighter(accent, 1.2) : Qt.darker(accent, 1.12)
    readonly property color accentSoft: mix(accent, surface, dark ? 0.24 : 0.11)
    readonly property color accentForeground: onColor(accent)
    readonly property color accentText: readableOnSurfaces(accent, dark ? 1.65 : 1.0, dark ? 1.12 : 0.9)
    readonly property color success: dark ? "#4cc38a" : "#1f7550"
    readonly property color successSoft: mix(success, surface, dark ? 0.18 : 0.11)
    readonly property color danger: "#b32638"
    readonly property color dangerSoft: mix(danger, surface, dark ? 0.22 : 0.1)
    readonly property color dangerForeground: onColor(danger)
    readonly property color dangerText: dark ? "#f0838e" : "#b32638"

    // Подложка карточки сводки на главной («жидкий кристалл» средствами QML).
    readonly property color crystalSurface: withAlpha(surface, dark ? 0.82 : 0.74)
    readonly property color crystalSurfaceEnd: withAlpha(surfaceMuted, dark ? 0.7 : 0.58)
    readonly property color crystalBorder: mix(border, accent, dark ? 0.22 : 0.16)
    readonly property color crystalHighlight: withAlpha("#ffffff", dark ? 0.14 : 0.9)
    readonly property color crystalSheen: withAlpha("#ffffff", dark ? 0.05 : 0.36)
    readonly property color crystalGlow: withAlpha(accent, dark ? 0.3 : 0.16)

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
    readonly property int swipeSettleDuration: 140     // минимальная доводка, мс
    readonly property int swipeSettleMaxDuration: 190  // максимальная доводка, мс
    readonly property real swipeMaxDimOpacity: 0.4  // затемнение фона при открытии

    function asColor(value) {
        return typeof value === "string" ? Qt.darker(value, 1) : value
    }

    function mix(first, second, ratio) {
        const a = asColor(first)
        const b = asColor(second)
        return Qt.rgba(
            a.r * ratio + b.r * (1 - ratio),
            a.g * ratio + b.g * (1 - ratio),
            a.b * ratio + b.b * (1 - ratio),
            1)
    }

    function withAlpha(value, alpha) {
        const c = asColor(value)
        return Qt.rgba(c.r, c.g, c.b, alpha)
    }

    function relativeLuminance(value) {
        const c = asColor(value)
        function linear(channel) {
            return channel <= 0.04045 ? channel / 12.92 : Math.pow((channel + 0.055) / 1.055, 2.4)
        }
        return 0.2126 * linear(c.r) + 0.7152 * linear(c.g) + 0.0722 * linear(c.b)
    }

    function contrastRatio(first, second) {
        const firstLuminance = relativeLuminance(first)
        const secondLuminance = relativeLuminance(second)
        return (Math.max(firstLuminance, secondLuminance) + 0.05)
            / (Math.min(firstLuminance, secondLuminance) + 0.05)
    }

    function onColor(background) {
        const white = Qt.rgba(1, 1, 1, 1)
        const darkInk = Qt.rgba(0.0784, 0.0902, 0.1137, 1)
        return contrastRatio(background, white) >= contrastRatio(background, darkInk)
            ? "#ffffff" : "#14171d"
    }

    // Оттенок акцента для текста на surface/accentSoft с контрастом не ниже WCAG AA.
    function readableOnSurfaces(baseColor, startFactor, step) {
        let candidate = baseColor
        for (let factor = startFactor; factor <= 4.0; factor += Math.abs(step)) {
            candidate = dark ? Qt.lighter(baseColor, factor) : Qt.darker(baseColor, factor)
            if (contrastRatio(candidate, surface) >= 4.5 && contrastRatio(candidate, accentSoft) >= 4.5)
                return candidate
        }
        return candidate
    }
}
