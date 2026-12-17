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

include("${Qt6Sql_DIR}/Qt6QSQLiteDriverPluginConfig.cmake" OPTIONAL)
if(TARGET Qt6::QSQLiteDriverPlugin)
    set_property(TEST storage.domain storage.attachments sync.core sync.lan ui.mock_repository ui.appearance APPEND PROPERTY ENVIRONMENT
        "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QSQLiteDriverPlugin>/.."
    )
endif()
