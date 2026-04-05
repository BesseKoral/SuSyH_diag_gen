# Создаем исполняемый файл для твоих кастомных тестов
add_executable(run_tests test_main.cpp)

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