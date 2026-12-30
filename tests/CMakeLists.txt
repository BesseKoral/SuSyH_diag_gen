find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    find_package(GTest QUIET)
endif()
if(NOT GTest_FOUND)
    include(FetchContent)
    FetchContent_Declare(
        googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    )
    FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

# Основной автоматический тестовый раннер (GoogleTest + CTest)
add_executable(dg_tests
    test_environment_baseline.cpp
    unit/test_core.cpp
    unit/test_io.cpp
    unit/test_adapter.cpp
    unit/test_processor.cpp
    unit/test_api.cpp
    integration/test_sqcd_2loop.cpp
)

target_include_directories(dg_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(dg_tests PRIVATE
    DG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    DG_DEFAULT_QGRAF_EXECUTABLE="${DG_QGRAF_EXECUTABLE}"
)

target_link_libraries(dg_tests PRIVATE
    dg_core
    GTest::gtest_main
    dg_compile_options
)

gtest_discover_tests(dg_tests)

# Вспомогательный ручной стенд-песочница (без повторной компиляции исходников src/)
add_executable(dg_sandbox
    test_main.cpp
)

target_compile_definitions(dg_sandbox PRIVATE
    DG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    DG_DEFAULT_QGRAF_EXECUTABLE="${DG_QGRAF_EXECUTABLE}"
)

target_link_libraries(dg_sandbox PRIVATE
    dg_core
    dg_compile_options
)
