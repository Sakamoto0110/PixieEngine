add_executable(projection-room src/main.cpp src/Room.cpp src/RoomRenderer.cpp src/RoomTests.cpp)
target_link_libraries(projection-room PRIVATE Pixie::Engine glfw)
target_compile_definitions(projection-room PRIVATE GLFW_INCLUDE_NONE
    PIXIE_PROJECTION_ROOM_FONT="${CMAKE_CURRENT_SOURCE_DIR}/../particles/fonts/inter-regular.ttf")
set_target_properties(projection-room PROPERTIES FOLDER samples)

include(${PROJECT_SOURCE_DIR}/cmake/PixieTargetDefaults.cmake)
pixie_target_defaults(projection-room)

if(PIXIE_ENGINE_BUILD_TESTS)
    add_test(NAME projection-room-simulation COMMAND projection-room --self-test on)
    if(PIXIE_DEVELOPMENT)
        foreach(pov IN ITEMS overhead angled first-person)
            add_test(NAME projection-room-lighting-${pov}
                COMMAND projection-room --verify-lighting on --pov ${pov})
        endforeach()
    endif()
endif()
