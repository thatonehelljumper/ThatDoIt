find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets)

# Platform adapters remain independent of storage and transport implementations.
add_library(thatdoit_platform STATIC
    ImagePicker.h
    ImagePicker.cpp
)
add_library(ThatDoIt::Platform ALIAS thatdoit_platform)

target_include_directories(thatdoit_platform PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_platform PUBLIC
    ThatDoIt::Core
    Qt6::Widgets
)
