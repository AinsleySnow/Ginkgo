add_library(
    ginkgo_parser
    OBJECT
    Lexer.cc
    Parser.cc
    Token.cc
    TokenSeq.cc
)

target_precompile_headers(
    ginkgo_parser
    PRIVATE Parser.h
    PRIVATE Token.h
    PRIVATE TokenSeq.h
    PRIVATE Lexer.h
)


set(ALL_OBJECT_FILES
    ${ALL_OBJECT_FILES} $<TARGET_OBJECTS:ginkgo_parser>
    PARENT_SCOPE)
