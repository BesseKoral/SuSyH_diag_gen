cmake_minimum_required(VERSION 3.16)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

project(DiagramGenerator VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(DG_BUILD_TESTS "Build DiagramGenerator unit and integration tests" ON)
option(DG_ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(DG_WARNINGS_AS_ERRORS "Treat compiler warnings as errors (-Werror)" ON)
set(DG_QGRAF_EXECUTABLE "" CACHE FILEPATH "Optional path to QGRAF executable for live integration tests")

# Единый интерфейсный таргет строгих флагов компиляции и санитайзеров
add_library(dg_compile_options INTERFACE)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(dg_compile_options INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -Wconversion
        -Wsign-conversion
        -Wcast-align
        -Wunused
        -Wnull-dereference
        -Wformat=2
    )
    if(DG_WARNINGS_AS_ERRORS)
        target_compile_options(dg_compile_options INTERFACE -Werror)
    endif()
    if(DG_ENABLE_SANITIZERS)
        target_compile_options(dg_compile_options INTERFACE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
        )
        target_link_options(dg_compile_options INTERFACE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
            -fno-sanitize-recover=all
        )
    endif()
endif()

add_subdirectory(src)

if(DG_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
