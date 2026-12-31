add_library(
    ginkgo_messages
    OBJECT
    msg-en.cc
    Msg.cc
)

target_precompile_headers(
    ginkgo_messages
    PRIVATE Msg.h
)

set(ALL_OBJECT_FILES
    ${ALL_OBJECT_FILES} $<TARGET_OBJECTS:ginkgo_messages>
    PARENT_SCOPE)
