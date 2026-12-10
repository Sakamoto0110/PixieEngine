if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.25)
    project(scene-lab LANGUAGES C CXX)
    if(NOT IS_ABSOLUTE "${PIXIE_SDK_ROOT}" OR NOT EXISTS "${PIXIE_SDK_ROOT}/sdk.json")
        message(FATAL_ERROR "Select an installed PIXIE_SDK_ROOT before configuring Lumen Lab.")
    endif()
    set(PIXIE_ENGINE_MODE PACKAGE)
    include("${PIXIE_SDK_ROOT}/cmake/PixieProject.cmake")
endif()

pixie_game(scene-lab CANDIDATE_AUTHORING NO_GENERIC_TESTS SOURCES src/LumenLab.cpp src/LabCheckpoint.cpp
    PROJECT_DIR "${CMAKE_CURRENT_SOURCE_DIR}" ASSETS fonts/inter-regular.ttf fonts/inter-license.txt
    audio/ambience.wav audio/button.wav audio/shutter.wav audio/plate.wav audio/power.wav audio/impact.wav audio/pickup.wav)

if(WIN32 AND PIXIE_DEV_CHANNEL AND PIXIE_ENGINE_BUILD_TESTS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME scene-lab-route
        COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/qualify.py"
            --player $<TARGET_FILE:scene-lab>
            --output "${CMAKE_CURRENT_BINARY_DIR}/checks/$<CONFIG>")
    add_test(NAME scene-lab-checkpoints
        COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/tests/qualify.py"
            --player $<TARGET_FILE:scene-lab>
            --output "${CMAKE_CURRENT_BINARY_DIR}/checks/$<CONFIG>-checkpoints"
            --checkpoints)
    set_tests_properties(scene-lab-route scene-lab-checkpoints PROPERTIES RUN_SERIAL TRUE TIMEOUT 150)
endif()
