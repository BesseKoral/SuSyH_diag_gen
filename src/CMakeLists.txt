set(DG_SOURCES
    api/generator.cpp
    core/dictionaries.cpp
    core/entities.cpp
    io/lexer.cpp
    io/theory_parser.cpp
    io/qgraf_parser.cpp
    adapter/qgraf_runner.cpp
)

add_library(dg_core STATIC ${DG_SOURCES})

target_compile_options(dg_core PRIVATE
    -Wall
    -Wextra
    -Wpedantic
    -Werror
    -Wshadow
    -Wconversion
    -Wsign-conversion
    -Wcast-align
    -Wunused
    -Wnull-dereference
    -Wformat=2
)

target_include_directories(dg_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
