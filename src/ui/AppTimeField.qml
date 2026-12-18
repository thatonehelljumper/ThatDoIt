import QtQuick
import QtQuick.Controls

AppField {
    id: control

    property bool updatingText: false
    property int cursorRequest: 0
    readonly property bool timeValid: isValidTime(text)

    placeholderText: qsTr("ЧЧ:ММ")
    inputMethodHints: Qt.ImhTime | Qt.ImhNoPredictive
    maximumLength: 5

    function normalizedTime(value) {
        const digits = String(value).replace(/\D/g, "").slice(0, 4)
        if (digits.length === 1 && parseInt(digits, 10) > 2)
            return "0" + digits + ":"
        if (digits.length >= 2)
            return digits.slice(0, 2) + ":" + digits.slice(2)
        return digits
    }

    function isValidTime(value) {
        if (value === "") return true
        const match = /^(\d{2}):(\d{2})$/.exec(value)
        return match !== null && parseInt(match[1], 10) <= 23 && parseInt(match[2], 10) <= 59
    }

    function cursorAfterDigits(formatted, digitCount) {
        if (digitCount <= 0) return 0
        var seen = 0
        for (var i = 0; i < formatted.length; ++i) {
            if (/\d/.test(formatted.charAt(i))) ++seen
            if (seen === digitCount)
                return digitCount === 2 && i + 1 < formatted.length ? i + 2 : i + 1
        }
        return formatted.length
    }

    onTextChanged: {
        if (updatingText) return
        ++cursorRequest
        const normalized = normalizedTime(text)
        if (normalized === text) return
        const oldCursor = cursorPosition
        const digitsBeforeCursor = text.slice(0, oldCursor).replace(/\D/g, "").length
        const singleHighHour = /^\d$/.test(text) && parseInt(text, 10) > 2
        const nextCursor = singleHighHour ? normalized.length : cursorAfterDigits(normalized, digitsBeforeCursor)
        const request = cursorRequest
        updatingText = true
        text = normalized
        cursorPosition = nextCursor
        updatingText = false
        Qt.callLater(function() {
            if (control.cursorRequest === request)
                control.cursorPosition = Math.min(nextCursor, control.text.length)
        })
    }

    Keys.onPressed: function(event) {
        if (event.key === Qt.Key_Backspace && cursorPosition === 3 && selectionStart === selectionEnd
                && text.charAt(2) === ":") {
            ++cursorRequest
            updatingText = true
            text = text.slice(0, 1) + text.slice(3)
            cursorPosition = 1
            updatingText = false
            event.accepted = true
        }
    }
}
