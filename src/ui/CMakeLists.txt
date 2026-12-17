add_library(thatdoit_ui STATIC
    MockAppRepository.h
    MockAppRepository.cpp
    RepositoryAdapter.h
    RepositoryAdapter.cpp
)

add_library(ThatDoIt::UI ALIAS thatdoit_ui)

target_include_directories(thatdoit_ui PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_ui PUBLIC
    ThatDoIt::Core
    ThatDoIt::Storage
    ThatDoIt::LanSync
    ThatDoIt::Platform
    Qt6::Core
    Qt6::Gui
)
