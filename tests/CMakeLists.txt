add_executable(thatdoit_core_smoke
    tst_core_smoke.cpp
)

target_link_libraries(thatdoit_core_smoke PRIVATE
    ThatDoIt::Core
    ThatDoIt::Sync
    Qt6::Test
)

add_test(NAME core.smoke COMMAND thatdoit_core_smoke)

add_executable(thatdoit_storage_tests
    tst_storage.cpp
)

target_link_libraries(thatdoit_storage_tests PRIVATE
    ThatDoIt::Storage
    Qt6::Test
)

add_test(NAME storage.domain COMMAND thatdoit_storage_tests)

add_executable(thatdoit_attachment_tests
    tst_attachments.cpp
)

target_link_libraries(thatdoit_attachment_tests PRIVATE
    ThatDoIt::Storage
    Qt6::Test
)

add_test(NAME storage.attachments COMMAND thatdoit_attachment_tests)

add_executable(thatdoit_sync_tests
    tst_sync.cpp
)

target_link_libraries(thatdoit_sync_tests PRIVATE
    ThatDoIt::Storage
    ThatDoIt::Sync
    Qt6::Test
)

add_test(NAME sync.core COMMAND thatdoit_sync_tests)

add_executable(thatdoit_lan_sync_tests
    tst_lan_sync.cpp
)

target_link_libraries(thatdoit_lan_sync_tests PRIVATE
    ThatDoIt::LanSync
    Qt6::Test
)

add_test(NAME sync.lan COMMAND thatdoit_lan_sync_tests)

add_executable(thatdoit_ui_tests
    tst_ui_repository.cpp
)

target_link_libraries(thatdoit_ui_tests PRIVATE
    ThatDoIt::UI
    Qt6::Test
)

add_test(NAME ui.mock_repository COMMAND thatdoit_ui_tests)

add_executable(thatdoit_ui_appearance_tests
    tst_ui_appearance.cpp
)

target_link_libraries(thatdoit_ui_appearance_tests PRIVATE
    ThatDoIt::UI
    Qt6::Test
)

add_test(NAME ui.appearance COMMAND thatdoit_ui_appearance_tests)

add_executable(thatdoit_ui_interaction_tests
    tst_ui_interaction.cpp
)

set(interaction_qml_files)
foreach(qml_file IN ITEMS
        Main.qml Theme.qml AppButton.qml AppField.qml AppTimeField.qml AppFlickable.qml AppTapHandler.qml AppCheckBox.qml AppCheckMark.qml AppSwitch.qml AppComboBox.qml AppScrollBar.qml AppDialog.qml DialogStack.qml
        NavigationPane.qml EntryRow.qml AttachmentList.qml
        SwipeDrawer.qml
        DayView.qml HistoryPanel.qml HomeView.qml PlannerView.qml TaskPanel.qml
        SearchView.qml NotificationsView.qml ConflictView.qml DevicesView.qml SettingsView.qml)
    set(qml_source "${PROJECT_SOURCE_DIR}/src/ui/${qml_file}")
    set_source_files_properties("${qml_source}" PROPERTIES QT_RESOURCE_ALIAS "${qml_file}")
    list(APPEND interaction_qml_files "${qml_source}")
endforeach()
set_source_files_properties(
    "${PROJECT_SOURCE_DIR}/src/ui/Theme.qml"
    "${PROJECT_SOURCE_DIR}/src/ui/DialogStack.qml"
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(thatdoit_ui_interaction_tests
    URI ThatDoIt
    VERSION 1.0
    NO_CACHEGEN
    QML_FILES ${interaction_qml_files}
)

target_link_libraries(thatdoit_ui_interaction_tests PRIVATE
    ThatDoIt::UI
    ThatDoIt::Platform
    Qt6::Test
    Qt6::Quick
    Qt6::QuickControls2
)

add_test(NAME ui.interaction COMMAND thatdoit_ui_interaction_tests)

include("${Qt6Sql_DIR}/Qt6QSQLiteDriverPluginConfig.cmake" OPTIONAL)
if(TARGET Qt6::QSQLiteDriverPlugin)
    set_property(TEST storage.domain storage.attachments sync.core sync.lan ui.mock_repository ui.appearance ui.interaction APPEND PROPERTY ENVIRONMENT
        "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QSQLiteDriverPlugin>/.."
    )
endif()
