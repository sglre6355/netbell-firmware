# Tests of the parts that do not need the hardware. They run on the PC:
#
#   cmake -G Ninja -S test -B build-test && cmake --build build-test && ctest --test-dir build-test
cmake_minimum_required(VERSION 3.22)
project(netbell_tests CXX C)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_EXTENSIONS OFF)
add_compile_options(-O1 -fsanitize=address,undefined)
add_link_options(-fsanitize=address,undefined)

include(FetchContent)
FetchContent_Declare(doctest
    URL https://github.com/doctest/doctest/archive/refs/tags/v2.4.12.tar.gz
    URL_HASH SHA256=73381c7aa4dee704bd935609668cf41880ea7f19fa0504a200e13b74999c2d70
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)  # only the header is needed
FetchContent_MakeAvailable(doctest)
add_library(test_main OBJECT main.cpp)
target_include_directories(test_main SYSTEM PUBLIC ${doctest_SOURCE_DIR})

set(warnings -Wall -Wextra -Wshadow -Werror)

include(../components/core/sources.cmake)
add_library(core ${core_sources})
target_include_directories(core PUBLIC ../components/core/include)
target_compile_options(core PRIVATE ${warnings})

add_library(simulation OBJECT core/simulation.cpp)
target_link_libraries(simulation PUBLIC core test_main)
target_compile_options(simulation PRIVATE ${warnings})

add_executable(core_tests
    core/alarms_test.cpp
    core/core_test.cpp
    core/time_zone_test.cpp)
target_link_libraries(core_tests PRIVATE simulation core test_main)
target_compile_options(core_tests PRIVATE ${warnings})

add_executable(driver_tests
    ../components/speaker/src/tones.cpp
    lcd/init_sequence_test.cpp
    speaker/tones_test.cpp)
target_include_directories(driver_tests PRIVATE ../components/lcd/src ../components/speaker/src)
target_compile_definitions(driver_tests PRIVATE DOCS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../docs")
target_link_libraries(driver_tests PRIVATE core test_main)
target_compile_options(driver_tests PRIVATE ${warnings})

enable_testing()
add_test(NAME core COMMAND core_tests)
add_test(NAME drivers COMMAND driver_tests)
