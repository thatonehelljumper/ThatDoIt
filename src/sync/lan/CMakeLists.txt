find_package(Qt6 6.8 REQUIRED COMPONENTS Network)

add_library(thatdoit_lan_sync STATIC
    DeviceIdentity.h
    LanSyncNode.h
    DeviceIdentity.cpp
    LanSyncNode.cpp
)

add_library(ThatDoIt::LanSync ALIAS thatdoit_lan_sync)

target_include_directories(thatdoit_lan_sync PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_lan_sync PUBLIC
    ThatDoIt::Storage
    ThatDoIt::Sync
    ThatDoIt::Platform
    Qt6::Network
)
