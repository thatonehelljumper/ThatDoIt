find_package(Qt6 6.8 REQUIRED COMPONENTS Sql)

add_library(thatdoit_storage STATIC
    AttachmentStore.h
    SqliteRepository.h
    StoragePaths.h
    AttachmentStore.cpp
    SqliteRepository.cpp
    StoragePaths.cpp
)

add_library(ThatDoIt::Storage ALIAS thatdoit_storage)

target_include_directories(thatdoit_storage PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_storage PUBLIC
    ThatDoIt::Core
    ThatDoIt::Sync
    Qt6::Sql
)
