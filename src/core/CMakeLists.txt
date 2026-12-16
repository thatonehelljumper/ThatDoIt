add_library(thatdoit_core STATIC
    AttachmentMetadata.h
    AttachmentPolicy.h
    Conflict.h
    DaySummary.h
    Device.h
    Entry.h
    IAppRepository.h
    Id.h
    Operation.h
    Space.h
    Validation.h
    AttachmentPolicy.cpp
    IAppRepository.cpp
    Id.cpp
    Validation.cpp
)

add_library(ThatDoIt::Core ALIAS thatdoit_core)

target_include_directories(thatdoit_core PUBLIC
    "${PROJECT_SOURCE_DIR}/src"
)

target_link_libraries(thatdoit_core PUBLIC
    Qt6::Core
)
