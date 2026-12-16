add_library(thatdoit_sync STATIC
    IOperationLog.h
    SyncEngine.h
    SyncProtocol.h
    IOperationLog.cpp
    SyncEngine.cpp
    SyncProtocol.cpp
)

add_library(ThatDoIt::Sync ALIAS thatdoit_sync)

target_include_directories(thatdoit_sync PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_sync PUBLIC
    ThatDoIt::Core
)
