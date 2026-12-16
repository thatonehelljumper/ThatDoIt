add_library(thatdoit_sync STATIC
    IOperationLog.h
    IOperationLog.cpp
)

add_library(ThatDoIt::Sync ALIAS thatdoit_sync)

target_include_directories(thatdoit_sync PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_sync PUBLIC
    ThatDoIt::Core
)
