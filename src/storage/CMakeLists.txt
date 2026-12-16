# SQLite implementation is introduced by the domain/storage task.
add_library(thatdoit_storage INTERFACE)
add_library(ThatDoIt::Storage ALIAS thatdoit_storage)

target_link_libraries(thatdoit_storage INTERFACE
    ThatDoIt::Core
    ThatDoIt::Sync
)
