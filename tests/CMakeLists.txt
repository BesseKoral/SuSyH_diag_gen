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

# 1. White-box модульные и математические тесты внутренних подсистем (с доступом к dg_internal_headers)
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
    DiagramGenerator::diagram_generator
    dg_internal_headers
    GTest::gtest_main
    dg_compile_options
)

gtest_discover_tests(dg_tests)

# 2. Black-box интеграционный тест публичного C++ API (линкует ТОЛЬКО DiagramGenerator::diagram_generator
#    БЕЗ dg_internal_headers — доказывает отсутствие утечки внутренних заголовков src/!)
add_executable(dg_public_api_tests
    integration/test_public_api.cpp
    integration/test_toy_theories.cpp
)

target_include_directories(dg_public_api_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(dg_public_api_tests PRIVATE
    DG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    DG_DEFAULT_QGRAF_EXECUTABLE="${DG_QGRAF_EXECUTABLE}"
)

target_link_libraries(dg_public_api_tests PRIVATE
    DiagramGenerator::diagram_generator
    GTest::gtest_main
    dg_compile_options
)

gtest_discover_tests(dg_public_api_tests)

# 3. Вспомогательный ручной стенд-песочница (также работает строго через публичный API)
add_executable(dg_sandbox
    test_main.cpp
)

target_compile_definitions(dg_sandbox PRIVATE
    DG_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    DG_DEFAULT_QGRAF_EXECUTABLE="${DG_QGRAF_EXECUTABLE}"
)

target_link_libraries(dg_sandbox PRIVATE
    DiagramGenerator::diagram_generator
    dg_compile_options
)
