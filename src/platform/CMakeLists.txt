find_package(Qt6 6.8 REQUIRED COMPONENTS Widgets Network)

# Platform adapters remain independent of storage and transport implementations.
add_library(thatdoit_platform STATIC
    AndroidGestures.h
    DatePicker.h
    DeviceName.h
    ImagePicker.h
    InputFocusFilter.h
    LaunchAtStartup.h
    NetworkInfo.h
    SelfSignedCertificate.h
    SystemBars.h
    SystemTheme.h
    AndroidGestures.cpp
    DatePicker.cpp
    DeviceName.cpp
    ImagePicker.cpp
    InputFocusFilter.cpp
    LaunchAtStartup.cpp
    NetworkInfo.cpp
    SelfSignedCertificate.cpp
    SystemBars.cpp
    SystemTheme.cpp
)
add_library(ThatDoIt::Platform ALIAS thatdoit_platform)

target_include_directories(thatdoit_platform PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_platform PUBLIC
    ThatDoIt::Core
    Qt6::Widgets
    Qt6::Network
    Qt6::Quick
)

if(WIN32)
    target_link_libraries(thatdoit_platform PRIVATE ncrypt wlanapi)
endif()
