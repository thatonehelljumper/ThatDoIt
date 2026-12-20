cmake_minimum_required(VERSION 3.21)

project(ThatDoIt VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Quick QuickControls2 Sql Widgets)

qt_standard_project_setup(REQUIRES 6.8)

if(ANDROID)
    include(FetchContent)
    FetchContent_Declare(
        android_openssl
        DOWNLOAD_EXTRACT_TIMESTAMP true
        URL https://github.com/KDAB/android_openssl/archive/b71f1470962019bd89534a2919f5925f93bc5779.zip
    )
    FetchContent_MakeAvailable(android_openssl)
    include(${android_openssl_SOURCE_DIR}/android_openssl.cmake)
endif()

add_subdirectory(src/core)
add_subdirectory(src/sync)
add_subdirectory(src/storage)
add_subdirectory(src/platform)
add_subdirectory(src/sync/lan)
add_subdirectory(src/ui)

qt_add_executable(ThatDoIt
    src/app/main.cpp
)

if(WIN32)
    target_sources(ThatDoIt PRIVATE src/app/ThatDoIt.rc)
endif()

if(ANDROID)
    add_android_openssl_libraries(ThatDoIt)
endif()

foreach(qml_file IN ITEMS
        Main.qml Theme.qml AppButton.qml AppField.qml AppTimeField.qml AppFlickable.qml AppTapHandler.qml AppCheckBox.qml AppCheckMark.qml AppSwitch.qml AppComboBox.qml AppScrollBar.qml AppDialog.qml DialogStack.qml
        SwipeDrawer.qml NavigationPane.qml EntryRow.qml AttachmentList.qml
        DayView.qml HistoryPanel.qml HomeView.qml PlannerView.qml TaskPanel.qml
        SearchView.qml NotificationsView.qml ConflictView.qml DevicesView.qml SettingsView.qml)
    set_source_files_properties("src/ui/${qml_file}" PROPERTIES QT_RESOURCE_ALIAS "${qml_file}")
endforeach()
set_source_files_properties(src/ui/Theme.qml src/ui/DialogStack.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

# Пиктограммы интерфейса и иконка приложения доступны в QML как "icons/<имя>.png".
set(thatdoit_icon_files atom edit menu plus x)
foreach(icon_file IN LISTS thatdoit_icon_files)
    set_source_files_properties("assets/ui/${icon_file}.png"
        PROPERTIES QT_RESOURCE_ALIAS "icons/${icon_file}.png")
endforeach()
set_source_files_properties(assets/icon/thatdoit_icon.png
    PROPERTIES QT_RESOURCE_ALIAS "icons/app.png")

qt_add_qml_module(ThatDoIt
    URI ThatDoIt
    VERSION 1.0
    QML_FILES
        src/ui/Main.qml
        src/ui/Theme.qml
        src/ui/AppButton.qml
        src/ui/AppField.qml
        src/ui/AppTimeField.qml
        src/ui/AppFlickable.qml
        src/ui/AppTapHandler.qml
        src/ui/AppCheckBox.qml
        src/ui/AppCheckMark.qml
        src/ui/AppSwitch.qml
        src/ui/AppComboBox.qml
        src/ui/AppScrollBar.qml
        src/ui/AppDialog.qml
        src/ui/DialogStack.qml
        src/ui/SwipeDrawer.qml
        src/ui/NavigationPane.qml
        src/ui/EntryRow.qml
        src/ui/AttachmentList.qml
        src/ui/DayView.qml
        src/ui/HistoryPanel.qml
        src/ui/HomeView.qml
        src/ui/PlannerView.qml
        src/ui/TaskPanel.qml
        src/ui/SearchView.qml
        src/ui/NotificationsView.qml
        src/ui/ConflictView.qml
        src/ui/DevicesView.qml
        src/ui/SettingsView.qml
    RESOURCES
        assets/ui/atom.png
        assets/ui/edit.png
        assets/ui/menu.png
        assets/ui/plus.png
        assets/ui/x.png
        assets/icon/thatdoit_icon.png
)

target_compile_definitions(ThatDoIt PRIVATE
    THATDOIT_VERSION="${PROJECT_VERSION}"
)

target_link_libraries(ThatDoIt PRIVATE
    ThatDoIt::Core
    ThatDoIt::Storage
    ThatDoIt::LanSync
    ThatDoIt::UI
    Qt6::Quick
    Qt6::QuickControls2
    Qt6::Widgets
)

set_target_properties(ThatDoIt PROPERTIES
    WIN32_EXECUTABLE TRUE
)

if(ANDROID)
    # Свой манифест и ресурсы (тема окна, стили системных полос).
    set_target_properties(ThatDoIt PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
    )
    set_property(TARGET ThatDoIt APPEND PROPERTY LINK_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/android/src/org/qtproject/example/ThatDoIt/DatePicker.java"
        "${CMAKE_CURRENT_SOURCE_DIR}/android/src/org/qtproject/example/ThatDoIt/WifiSsid.java"
        "${CMAKE_CURRENT_SOURCE_DIR}/android/src/org/qtproject/qt/android/ThatDoItActivity.java"
    )
endif()

include(CTest)
if(BUILD_TESTING AND NOT ANDROID)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
    add_subdirectory(tests)
endif()
