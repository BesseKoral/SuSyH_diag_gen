# Используем абсолютные пути от корня проекта, чтобы избежать путаницы
add_executable(run_tests 
    test_main.cpp 
    ${CMAKE_SOURCE_DIR}/src/core/dictionaries.cpp
    ${CMAKE_SOURCE_DIR}/src/core/entities.cpp
    ${CMAKE_SOURCE_DIR}/src/io/lexer.cpp
    ${CMAKE_SOURCE_DIR}/src/io/theory_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/qgraf_runner.cpp
    ${CMAKE_SOURCE_DIR}/src/io/qgraf_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/processor/manipulator.cpp # <--- ДОБАВЛЕНО
)

# Указываем, где искать заголовки
target_include_directories(run_tests PRIVATE 
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/io
    ${CMAKE_SOURCE_DIR}/src/adapter
    ${CMAKE_SOURCE_DIR}/src/processor # <--- ДОБАВЛЕНО
)

# Смягченные флаги: проверяем код на адекватность, но без фанатизма
target_compile_options(run_tests PRIVATE 
    -Wall 
    -Wextra 
    -Wpedantic
)

# Линкуем только твою библиотеку dg_core
target_link_libraries(run_tests PRIVATE dg_core)

add_test(NAME SimpleCoreTests COMMAND run_tests)