add_executable(thatdoit_core_smoke
    tst_core_smoke.cpp
)

target_link_libraries(thatdoit_core_smoke PRIVATE
    ThatDoIt::Core
    ThatDoIt::Sync
    Qt6::Test
)

add_test(NAME core.smoke COMMAND thatdoit_core_smoke)
