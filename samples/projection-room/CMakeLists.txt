add_executable(projection-room src/main.cpp src/RoomMesh.cpp)
target_link_libraries(projection-room PRIVATE Pixie::Engine)
set_target_properties(projection-room PROPERTIES FOLDER samples)

include(${PROJECT_SOURCE_DIR}/cmake/PixieTargetDefaults.cmake)
pixie_target_defaults(projection-room)

if(PIXIE_ENGINE_BUILD_TESTS)
    add_test(NAME projection-room-simulation COMMAND projection-room --self-test on)
endif()
