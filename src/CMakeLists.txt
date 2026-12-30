set(DG_SOURCES
    api/generator.cpp
    core/dictionaries.cpp
    core/entities.cpp
    io/lexer.cpp
    io/theory_parser.cpp
    io/qgraf_parser.cpp
    io/serializer.cpp
    adapter/qgraf_runner.cpp
    processor/manipulator.cpp
)

add_library(dg_core STATIC ${DG_SOURCES})

target_include_directories(dg_core
    PUBLIC
        ${PROJECT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(dg_core PRIVATE dg_compile_options)
