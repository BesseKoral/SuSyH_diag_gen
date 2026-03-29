include(FetchContent)

FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)


# Применяем этот фикс только если компилируем под Windows
if(WIN32)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
endif()

FetchContent_MakeAvailable(googletest)

add_executable(run_tests test_main.cpp)

target_compile_options(run_tests PRIVATE -Wall -Wextra -Wpedantic -Werror -Wshadow -Wconversion)

# СВЯЗЫВАЕМ ВСЁ ВМЕСТЕ:
# Подключаем к тестам:
# 1. gtest_main (сама система тестирования)
# 2. dg_core (НАША библиотека из папки src, чтобы мы могли тестировать наш код!)
target_link_libraries(run_tests 
    PRIVATE 
    gtest_main 
    dg_core
)

include(GoogleTest)
gtest_discover_tests(run_tests)