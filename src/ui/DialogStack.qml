pragma Singleton
import QtQuick

QtObject {
    id: stack

    property var dialogs: []

    function register(dialog) {
        unregister(dialog)
        dialogs = dialogs.concat([dialog])
    }

    function unregister(dialog) {
        dialogs = dialogs.filter(function(candidate) { return candidate !== dialog })
    }

    function closeTop() {
        while (dialogs.length > 0) {
            const dialog = dialogs[dialogs.length - 1]
            if (dialog && dialog.opened) {
                dialog.close()
                return true
            }
            unregister(dialog)
        }
        return false
    }
}
