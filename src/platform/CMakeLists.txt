# Platform adapters remain independent of GUI, storage and transport implementations.
add_library(thatdoit_platform INTERFACE)
add_library(ThatDoIt::Platform ALIAS thatdoit_platform)

target_link_libraries(thatdoit_platform INTERFACE
    ThatDoIt::Core
)
