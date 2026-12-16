cmake_minimum_required(VERSION 3.21)

project(ThatDoIt VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Quick QuickControls2)

qt_standard_project_setup(REQUIRES 6.8)

add_subdirectory(src/core)
add_subdirectory(src/sync)
add_subdirectory(src/storage)
add_subdirectory(src/platform)

qt_add_executable(ThatDoIt
    src/app/main.cpp
)

set_source_files_properties(src/ui/Main.qml PROPERTIES
    QT_RESOURCE_ALIAS Main.qml
)

qt_add_qml_module(ThatDoIt
    URI ThatDoIt
    VERSION 1.0
    QML_FILES src/ui/Main.qml
)

target_compile_definitions(ThatDoIt PRIVATE
    THATDOIT_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(ThatDoIt PRIVATE
    ThatDoIt::Core
    Qt6::Quick
    Qt6::QuickControls2
)

set_target_properties(ThatDoIt PROPERTIES
    WIN32_EXECUTABLE TRUE
)

include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
