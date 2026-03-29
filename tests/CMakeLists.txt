add_executable(run_tests test_main.cpp)
target_compile_options(run_tests PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(run_tests PRIVATE dg_core)
add_test(NAME SimpleCoreTests COMMAND run_tests)
