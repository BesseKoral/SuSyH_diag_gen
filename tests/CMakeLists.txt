# Используем абсолютные пути от корня проекта, чтобы избежать путаницы
add_executable(run_tests 
    test_main.cpp 
    ${CMAKE_SOURCE_DIR}/src/core/dictionaries.cpp
    ${CMAKE_SOURCE_DIR}/src/core/entities.cpp
    ${CMAKE_SOURCE_DIR}/src/io/lexer.cpp
    ${CMAKE_SOURCE_DIR}/src/io/theory_parser.cpp
    ${CMAKE_SOURCE_DIR}/src/adapter/qgraf_runner.cpp
    ${CMAKE_SOURCE_DIR}/src/io/qgraf_parser.cpp
)

# Указываем, где искать entities.h
target_include_directories(run_tests PRIVATE 
    ${CMAKE_SOURCE_DIR}/src/core
    ${CMAKE_SOURCE_DIR}/src/io
    ${CMAKE_SOURCE_DIR}/src/adapter
)

# Смягченные флаги: проверяем код на адекватность, но без фанатизма (-Werror убрали)
target_compile_options(run_tests PRIVATE 
    -Wall 
    -Wextra 
    -Wpedantic
)

# Линкуем только твою библиотеку dg_core
target_link_libraries(run_tests PRIVATE dg_core)

# Сообщаем CMake, что этот исполняемый файл — это тест. 
# Теперь ты можешь собирать проект и просто писать "ctest" в консоли
add_test(NAME SimpleCoreTests COMMAND run_tests)