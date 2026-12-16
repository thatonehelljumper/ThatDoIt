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

include("${Qt6Sql_DIR}/Qt6QSQLiteDriverPluginConfig.cmake" OPTIONAL)
if(TARGET Qt6::QSQLiteDriverPlugin)
    set_property(TEST storage.domain APPEND PROPERTY ENVIRONMENT
        "QT_PLUGIN_PATH=$<TARGET_FILE_DIR:Qt6::QSQLiteDriverPlugin>/.."
    )
endif()
