if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.25)
    project(lumen-facility LANGUAGES C CXX)
    set(PIXIE_ENGINE_MODE PACKAGE)
    include("${PIXIE_SDK_ROOT}/cmake/PixieProject.cmake")
endif()

pixie_game(lumen-facility CANDIDATE_AUTHORING NO_GENERIC_TESTS
    SOURCES src/FacilityProject.cpp src/FacilityDrawing.cpp
    PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}" ASSETS fonts/inter-regular.ttf fonts/inter-license.txt
    audio/ambience.wav audio/button.wav audio/power.wav audio/shutter.wav audio/pickup.wav)

if(WIN32 AND PIXIE_DEV_CHANNEL AND PIXIE_ENGINE_BUILD_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME lumen-facility-route
        COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/qualify.py"
            --player $<TARGET_FILE:lumen-facility> --output "${CMAKE_CURRENT_BINARY_DIR}/checks/$<CONFIG>")
    set_tests_properties(lumen-facility-route PROPERTIES RUN_SERIAL TRUE TIMEOUT 150)
endif()
