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
FetchContent_Declare(cjson
    URL https://github.com/DaveGamble/cJSON/archive/refs/tags/v1.7.19.tar.gz
    URL_HASH SHA256=7fa616e3046edfa7a28a32d5f9eacfd23f92900fe1f8ccd988c1662f30454562
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR none)
FetchContent_MakeAvailable(doctest cjson)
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

add_library(cjson ${cjson_SOURCE_DIR}/cJSON.c)
target_include_directories(cjson SYSTEM PUBLIC ${cjson_SOURCE_DIR})
add_executable(api_tests ../components/api/src/api.cpp api/api_test.cpp)
target_include_directories(api_tests PRIVATE ../components/api/include)
target_link_libraries(api_tests PRIVATE simulation core cjson test_main)
target_compile_options(api_tests PRIVATE ${warnings})

add_executable(driver_tests
    ../components/bell_motor/src/bell_motor.cpp
    bell_motor/bell_motor_test.cpp
    ../components/wifi/src/wifi.cpp
    wifi/wifi_test.cpp
    ../components/speaker/src/pulse_modulator.cpp
    ../components/speaker/src/tones.cpp
    ../components/speaker/src/volume.cpp
    lcd/init_sequence_test.cpp
    speaker/pulse_modulator_test.cpp
    speaker/tones_test.cpp)
target_include_directories(driver_tests PRIVATE
    fakes ../components/bell_motor/include ../components/io_expander/include ../components/wifi/include
    ../components/lcd/src ../components/speaker/src)
target_compile_definitions(driver_tests PRIVATE DOCS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../docs")
target_link_libraries(driver_tests PRIVATE core test_main)
target_compile_options(driver_tests PRIVATE ${warnings})

add_executable(ble_setup_tests
    ../components/ble_setup/src/improv.cpp
    ../components/ble_setup/src/message.cpp
    ble_setup/improv_test.cpp
    ble_setup/message_test.cpp)
target_include_directories(ble_setup_tests PRIVATE ../components/ble_setup/src)
target_link_libraries(ble_setup_tests PRIVATE test_main)
target_compile_options(ble_setup_tests PRIVATE ${warnings})

add_executable(updater_tests
    ../components/updater/src/update_log.cpp
    updater/download_test.cpp
    updater/update_log_test.cpp)
target_include_directories(updater_tests PRIVATE ../components/updater/src)
target_link_libraries(updater_tests PRIVATE simulation core test_main)
target_compile_options(updater_tests PRIVATE ${warnings})

include(../components/files/sources.cmake)
add_library(files ${files_sources})
target_include_directories(files PUBLIC ../components/files/include)
target_link_libraries(files PUBLIC core PRIVATE cjson)
target_compile_options(files PRIVATE ${warnings})

add_executable(check_file ../tools/check_file.cpp)
target_link_libraries(check_file PRIVATE files)
target_compile_options(check_file PRIVATE ${warnings})

add_executable(files_tests
    files/face_file_test.cpp
    files/file_store_test.cpp
    files/sound_file_test.cpp)
target_compile_definitions(files_tests PRIVATE
    DEFAULT_FACE="${CMAKE_CURRENT_SOURCE_DIR}/../faces/analog.json"
    DOCS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../docs")
target_link_libraries(files_tests PRIVATE simulation files test_main)
target_compile_options(files_tests PRIVATE ${warnings})

enable_testing()
add_test(NAME api COMMAND api_tests)
add_test(NAME ble_setup COMMAND ble_setup_tests)
add_test(NAME core COMMAND core_tests)
add_test(NAME drivers COMMAND driver_tests)
add_test(NAME files COMMAND files_tests)
add_test(NAME updater COMMAND updater_tests)

find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME check_file COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/files/check_file_test.py
        $<TARGET_FILE:check_file>)
    set(NETBELL_FIREFOX "" CACHE FILEPATH "Run LAN page tests with this Firefox executable")
    if(NETBELL_FIREFOX)
        add_test(NAME lan_page COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/lan_page/run.py
            ${NETBELL_FIREFOX})
    endif()
endif()
