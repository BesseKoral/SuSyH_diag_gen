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
add_library(DiagramGenerator::diagram_generator ALIAS dg_core)

# Публичный таргет экспортирует ТОЛЬКО директорию include/ (чистая модель данных AST,
# сериализатор и фасад DiagramGenerator). Внутренние движки src/ строго PRIVATE!
target_include_directories(dg_core
    PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(dg_core PRIVATE dg_compile_options)

# Внутренний интерфейсный таргет исключительно для white-box unit-тестов (dg_tests)
add_library(dg_internal_headers INTERFACE)
target_include_directories(dg_internal_headers INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
