# Tests run through CTest: ctest --preset vs2026-debug (or -release). Each executable runs the tests
# registered in its sources and exits 1 if any check fails.

include(${PROJECT_SOURCE_DIR}/cmake/PixieTargetDefaults.cmake)

foreach(data_case RANGE 0 12)
    add_library(data-contract-${data_case} OBJECT EXCLUDE_FROM_ALL capi/DataContractCompile.cpp)
    target_compile_definitions(data-contract-${data_case} PRIVATE PIXIE_DATA_CASE=${data_case})
    target_link_libraries(data-contract-${data_case} PRIVATE Pixie::Runtime)
    pixie_target_defaults(data-contract-${data_case})
    set_target_properties(data-contract-${data_case} PROPERTIES FOLDER tests)
endforeach()
add_test(NAME declarative-data-contract COMMAND ${CMAKE_COMMAND}
    "-DBUILD_DIR=${CMAKE_BINARY_DIR}" "-DCONFIG=$<CONFIG>"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/capi/RunDataContractCompile.cmake)
set_tests_properties(declarative-data-contract PROPERTIES RUN_SERIAL TRUE TIMEOUT 300)

if(PIXIE_DEV_CHANNEL)
    add_library(candidate-authoring-probe-module MODULE capi/CandidateAuthoringProbe.cpp
        ${PROJECT_SOURCE_DIR}/capi/src/GameModuleEntry.cpp)
    target_compile_definitions(candidate-authoring-probe-module PRIVATE PIXIE_CANDIDATE_AUTHORING)
    target_link_libraries(candidate-authoring-probe-module PRIVATE Pixie::Runtime)
    pixie_target_defaults(candidate-authoring-probe-module)
    set_target_properties(candidate-authoring-probe-module PROPERTIES FOLDER tests)
    add_library(channel-write-probe-module MODULE devchannel/NativeWriteProbe.cpp)
    target_link_libraries(channel-write-probe-module PRIVATE Pixie::Runtime)
    pixie_target_defaults(channel-write-probe-module)
    set_target_properties(channel-write-probe-module PROPERTIES FOLDER tests)
    add_executable(devchannel-tests devchannel/DispatcherTests.cpp)
    if(WIN32)
        target_sources(devchannel-tests PRIVATE devchannel/LocalChannelTests.cpp)
        target_link_libraries(devchannel-tests PRIVATE advapi32)
    endif()
    target_include_directories(devchannel-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(devchannel-tests PRIVATE Pixie::Shared glfw nlohmann_json::nlohmann_json)
    pixie_target_defaults(devchannel-tests)
    set_target_properties(devchannel-tests PROPERTIES FOLDER tests)
    add_test(NAME devchannel-tests COMMAND devchannel-tests)
    set_tests_properties(devchannel-tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60 LABELS devchannel)
endif()

if(PIXIE_DEVELOPMENT)
    add_executable(project-debug-tests TestMain.cpp engine/ProjectDebugTests.cpp
        ${PROJECT_SOURCE_DIR}/engine/app/src/DebugConsole.cpp)
    target_include_directories(project-debug-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/engine/app/src)
    target_link_libraries(project-debug-tests PRIVATE Pixie::Shared glfw nlohmann_json::nlohmann_json)
    target_compile_definitions(project-debug-tests PRIVATE GLFW_INCLUDE_NONE)
    pixie_target_defaults(project-debug-tests)
    set_target_properties(project-debug-tests PROPERTIES FOLDER tests)
    add_test(NAME project-debug-tests COMMAND project-debug-tests)
    set_tests_properties(project-debug-tests PROPERTIES RUN_SERIAL TRUE TIMEOUT 60 LABELS player)
endif()

add_executable(engine-tests
    ${PROJECT_SOURCE_DIR}/engine/app/src/DebugConsole.cpp
    ${PROJECT_SOURCE_DIR}/engine/app/src/DebugOverlay.cpp
    TestMain.cpp
    engine/CameraTests.cpp
    engine/Native3DTests.cpp
    engine/ViewTests.cpp
    engine/ShapeCoverageTests.cpp
    engine/FixedStepperTests.cpp
    engine/DeterministicCaptureTests.cpp
    engine/InputTests.cpp
    engine/DebugConsoleTests.cpp
    engine/DebugOverlayTests.cpp
    engine/HudSessionTests.cpp
    engine/PlayerDebugTests.cpp
    engine/TextTests.cpp
    engine/TelemetryTests.cpp
)
set_target_properties(engine-tests PROPERTIES FOLDER tests)
target_include_directories(engine-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/engine/app/src)
# GLFW for the hidden window text is drawn in; the font is the particles sample's copy of Inter.
target_link_libraries(engine-tests PRIVATE Pixie::Engine glfw stb_easy_font)
target_compile_definitions(engine-tests PRIVATE GLFW_INCLUDE_NONE
    "PIXIE_TEST_FONT=\"${PROJECT_SOURCE_DIR}/samples/particles/fonts/inter-regular.ttf\"")
pixie_target_defaults(engine-tests)
add_test(NAME engine-tests COMMAND engine-tests)

add_executable(runtime-tests
    benchmarks/PhysicsWorkload2D.cpp
    runtime/PhysicsWorkloadTests.cpp
    runtime/ColliderEditingTests.cpp
    runtime/PhysicsDebugTests.cpp
    runtime/PhysicsEventsTests.cpp
    runtime/BodyQualificationTests.cpp
    runtime/RigidBodyTests.cpp
    runtime/CollisionMovementTests.cpp
    runtime/CharacterCouplingTests.cpp
    runtime/SceneMovementTests.cpp
    runtime/MotorGravityTests.cpp
    TestMain.cpp
    runtime/ComponentTypesTests.cpp
    runtime/CompoundAuthoringTests.cpp
    runtime/CollisionLayersTests.cpp
    runtime/OrderIndependenceTests.cpp
    runtime/ParentingTests.cpp
    runtime/ParticleTests.cpp
    runtime/ParticlePhysicsTests.cpp
    runtime/PathTests.cpp
    runtime/CullingTests.cpp
    runtime/PickingTests.cpp
    runtime/ProjectFileTests.cpp
    runtime/RandomTests.cpp
    runtime/SceneTests.cpp
    runtime/SpatialGridTests.cpp
    runtime/SpriteAtlasTests.cpp
    runtime/SpriteTests.cpp
    runtime/TextTests.cpp
    runtime/UserDataTests.cpp
    runtime/WorldTests.cpp
    runtime/InputControlTests.cpp
    runtime/HudTests.cpp
    runtime/LightingEnvironmentTests.cpp
    runtime/PresentationTests.cpp
    runtime/Native3DPhysicsTests.cpp
    runtime/StaticModel3DTests.cpp
    runtime/TelemetryTests.cpp
)
set_target_properties(runtime-tests PROPERTIES FOLDER tests)
target_include_directories(runtime-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(runtime-tests PRIVATE Pixie::Runtime nlohmann_json::nlohmann_json)
target_compile_definitions(runtime-tests PRIVATE
    "PIXIE_TEST_FONT=\"${PROJECT_SOURCE_DIR}/samples/particles/fonts/inter-regular.ttf\""
    "PIXIE_TEST_MOVEMENT_V1_SCENE=\"${CMAKE_CURRENT_SOURCE_DIR}/runtime/fixtures/movement-lab-v1.scene\""
    "PIXIE_TEST_PARENTING_SCENE=\"${CMAKE_CURRENT_SOURCE_DIR}/runtime/fixtures/native-parenting/scenes/main.scene\"")
pixie_target_defaults(runtime-tests)
add_test(NAME runtime-tests COMMAND runtime-tests)

add_executable(independent-destinations-tests TestMain.cpp runtime/IndependentDestinations.cpp)
target_include_directories(independent-destinations-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(independent-destinations-tests PRIVATE Pixie::Shared)
pixie_target_defaults(independent-destinations-tests)
set_target_properties(independent-destinations-tests PROPERTIES FOLDER tests)
add_test(NAME independent-destinations COMMAND independent-destinations-tests)
set_tests_properties(independent-destinations PROPERTIES TIMEOUT 90)

# Separate processes exercise the same public authoring path against one synthetic project.
add_executable(scene-save-tests runtime/SceneSaveTests.cpp ${PROJECT_SOURCE_DIR}/tools/export/Process.cpp)
target_include_directories(scene-save-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${PROJECT_SOURCE_DIR}/tools/export)
target_link_libraries(scene-save-tests PRIVATE Pixie::Shared)
pixie_target_defaults(scene-save-tests)
set_target_properties(scene-save-tests PROPERTIES FOLDER tests)
add_test(NAME scene-save COMMAND scene-save-tests)
set_tests_properties(scene-save PROPERTIES TIMEOUT 90)

# Explicit experimental scope-gravity qualification; does not enable a runtime feature.
add_executable(local-gravity-runtime-probe qualification/local-gravity/runtime.cpp)
target_link_libraries(local-gravity-runtime-probe PRIVATE Pixie::Runtime)
target_compile_definitions(local-gravity-runtime-probe PRIVATE
    "PIXIE_SCOPE_QUALIFICATION_SCENE_ROOT=\"${PROJECT_SOURCE_DIR}/samples\"")
pixie_target_defaults(local-gravity-runtime-probe)
set_target_properties(local-gravity-runtime-probe PROPERTIES FOLDER tests)
add_test(NAME local-gravity-runtime-qualification COMMAND local-gravity-runtime-probe)
set_tests_properties(local-gravity-runtime-qualification PROPERTIES
    RUN_SERIAL TRUE TIMEOUT 120 LABELS "physics;experimental")
add_test(NAME local-gravity-world-base-rejection COMMAND ${CMAKE_COMMAND}
    "-DPROBE=$<TARGET_FILE:local-gravity-runtime-probe>"
    "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/local-gravity-world-base-$<CONFIG>.log"
    -P ${CMAKE_CURRENT_SOURCE_DIR}/qualification/local-gravity/CheckWorldBaseRejection.cmake)
set_tests_properties(local-gravity-world-base-rejection PROPERTIES
    RUN_SERIAL TRUE TIMEOUT 120 LABELS "physics;experimental;rejection")

# B0-C1: context-free native identity checks and pre-factory module refusal.
add_executable(sdk-identity-test capi/SdkIdentity.c)
target_link_libraries(sdk-identity-test PRIVATE Pixie::Shared)
set_target_properties(sdk-identity-test PROPERTIES FOLDER tests)
if(MSVC)
    target_compile_options(sdk-identity-test PRIVATE /W4 /WX)
endif()

if(PIXIE_DEVELOPMENT)
    add_library(null-game-module MODULE capi/NullModule.c)
    target_include_directories(null-game-module PRIVATE ${PROJECT_SOURCE_DIR}/capi/include
        "${PIXIE_SDK_GENERATED_INCLUDE_DIR}")
    add_executable(module-lifetime capi/ModuleLifetime.c)
    target_compile_definitions(module-lifetime PRIVATE
        "PIXIE_TEST_COMPILER=\"${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}\"")
    target_link_libraries(module-lifetime PRIVATE Pixie::Shared glfw)
    if(MSVC)
        target_compile_options(null-game-module PRIVATE /W4 /WX)
        target_compile_options(module-lifetime PRIVATE /W4 /WX)
    endif()
    set(pixie_identity_case_names missing-identity wrong-api wrong-sdk wrong-config wrong-profile)
    set(pixie_identity_modules "")
    foreach(pixie_identity_case RANGE 0 4)
        list(GET pixie_identity_case_names ${pixie_identity_case} pixie_identity_case_name)
        set(pixie_identity_target sdk-negative-${pixie_identity_case_name})
        add_library(${pixie_identity_target} MODULE capi/IncompatibleModule.c)
        target_include_directories(${pixie_identity_target} PRIVATE ${PROJECT_SOURCE_DIR}/capi/include
            "${PIXIE_SDK_GENERATED_INCLUDE_DIR}")
        target_compile_definitions(${pixie_identity_target} PRIVATE PIXIE_IDENTITY_CASE=${pixie_identity_case})
        set_target_properties(${pixie_identity_target} PROPERTIES FOLDER tests)
        if(MSVC)
            target_compile_options(${pixie_identity_target} PRIVATE /W4 /WX)
        endif()
        list(APPEND pixie_identity_modules $<TARGET_FILE:${pixie_identity_target}>)
    endforeach()
    add_test(NAME sdk-identity COMMAND sdk-identity-test ${pixie_identity_modules}
        $<TARGET_FILE:null-game-module>)
    add_library(compatible-cpp-module MODULE capi/CppModule.cpp ${PROJECT_SOURCE_DIR}/capi/src/GameModuleEntry.cpp)
    target_link_libraries(compatible-cpp-module PRIVATE Pixie::Runtime)
    pixie_target_defaults(compatible-cpp-module)
    set_target_properties(compatible-cpp-module PROPERTIES FOLDER tests)
    add_test(NAME sdk-identity-cpp-module COMMAND sdk-identity-test ${pixie_identity_modules}
        $<TARGET_FILE:compatible-cpp-module>)
    set_tests_properties(sdk-identity-cpp-module PROPERTIES TIMEOUT 30 LABELS sdk)
else()
    add_test(NAME sdk-identity COMMAND sdk-identity-test)
endif()
set_tests_properties(sdk-identity PROPERTIES TIMEOUT 30 LABELS sdk)

add_executable(msvc-compatibility-test capi/MsvcCompatibility.cpp)
target_link_libraries(msvc-compatibility-test PRIVATE version)
pixie_target_defaults(msvc-compatibility-test)
set_target_properties(msvc-compatibility-test PROPERTIES FOLDER tests)
add_test(NAME msvc-compatibility COMMAND msvc-compatibility-test)
set_tests_properties(msvc-compatibility PROPERTIES TIMEOUT 30 LABELS sdk)



# Explicit headless qualification tool, not an implicit CTest performance budget.
add_executable(physics-benchmark benchmarks/PhysicsTelemetry.cpp benchmarks/PhysicsWorkload2D.cpp)
set_target_properties(physics-benchmark PROPERTIES FOLDER tests)
target_link_libraries(physics-benchmark PRIVATE Pixie::Runtime)
pixie_target_defaults(physics-benchmark)

# Lighting through a ProjectSession, in a hidden OpenGL 4.5 window.
add_executable(lighting-tests runtime/LightingTests.cpp)
set_target_properties(lighting-tests PROPERTIES FOLDER tests)
target_include_directories(lighting-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(lighting-tests PRIVATE Pixie::Runtime glfw nlohmann_json::nlohmann_json)
target_compile_definitions(lighting-tests PRIVATE
    "PIXIE_TEST_FONT=\"${PROJECT_SOURCE_DIR}/samples/particles/fonts/inter-regular.ttf\"")
pixie_target_defaults(lighting-tests)
add_test(NAME lighting-tests COMMAND lighting-tests)

# Lighting budgets (PIXIE-TASK-217) through a ProjectSession: an explicit measurement tool, not a CTest test.
add_executable(lighting-budget benchmarks/LightingBudget.cpp)
set_target_properties(lighting-budget PROPERTIES FOLDER tests)
target_link_libraries(lighting-budget PRIVATE Pixie::Runtime glfw)
pixie_target_defaults(lighting-budget)

# The L0 lighting prototype (PIXIE-TASK-213): an explicit measurement tool, not a CTest test.
add_executable(lighting-prototype benchmarks/LightingPrototype.cpp)
set_target_properties(lighting-prototype PROPERTIES FOLDER tests)
target_link_libraries(lighting-prototype PRIVATE Pixie::Engine glfw)
target_compile_definitions(lighting-prototype PRIVATE GLFW_INCLUDE_NONE)
pixie_target_defaults(lighting-prototype)

# The C API's test: a C program that loads a game's capi library at run time. Each library
# registers its own CTest test with it (see pixie_add_capi_library in capi/CMakeLists.txt).
add_executable(capi-test capi/CapiTest.c)
set_target_properties(capi-test PROPERTIES FOLDER tests C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_include_directories(capi-test PRIVATE ${PROJECT_SOURCE_DIR}/capi/include)
target_link_libraries(capi-test PRIVATE glfw)
# A font for the project the test writes: the particles sample's copy of Inter.
target_compile_definitions(capi-test PRIVATE
    "PIXIE_TEST_COMPILER=\"${CMAKE_C_COMPILER_ID} ${CMAKE_C_COMPILER_VERSION}\""
    "PIXIE_TEST_FONT=\"${PROJECT_SOURCE_DIR}/samples/particles/fonts/inter-regular.ttf\"")
if(MSVC)
    target_compile_options(capi-test PRIVATE /W4 /WX /utf-8)
else()
    target_compile_options(capi-test PRIVATE -Wall -Wextra -Werror)
    target_link_libraries(capi-test PRIVATE ${CMAKE_DL_LIBS})
endif()

# The generic library runs no game of its own: its test creates a project in a folder of the build
# tree and drives it through creating, editing, saving, playing, and stopping.
if(TARGET pixie_shared)
    add_test(NAME pixie-scene-capi
             COMMAND capi-test $<TARGET_FILE:pixie_shared> --project ${CMAKE_CURRENT_BINARY_DIR}/capi-project)
    add_test(NAME compound-authoring
             COMMAND capi-test $<TARGET_FILE:pixie_shared> --compounds ${CMAKE_CURRENT_BINARY_DIR}/compound-project)
    add_test(NAME collision-layers
             COMMAND capi-test $<TARGET_FILE:pixie_shared> --layers ${CMAKE_CURRENT_BINARY_DIR}/layer-project)
    add_test(NAME body-authoring
             COMMAND capi-test $<TARGET_FILE:pixie_shared> --bodies ${CMAKE_CURRENT_BINARY_DIR}/body-project)
    add_test(NAME movement-authoring
             COMMAND capi-test $<TARGET_FILE:pixie_shared> --movement ${CMAKE_CURRENT_BINARY_DIR}/movement-project)
endif()

# Tests that run a player from a folder of their own, not bin/, find an OpenGL provider there only if
# it is put beside the player: CI passes its pinned software renderer, a GPU machine passes nothing.
set(PIXIE_TEST_GRAPHICS_RUNTIME "" CACHE PATH "Optional software OpenGL provider for tests that run a player outside bin/")

# A project with code made from the templates, built as a project of its own against this engine, and
# its library driven by capi-test (see the script). It builds the engine again, so it is the slowest.
add_test(NAME project-code
         COMMAND ${CMAKE_COMMAND} -DENGINE=${PROJECT_SOURCE_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/project-code
                 -DCONFIG=$<CONFIG> "-DGENERATOR=${CMAKE_GENERATOR}" "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
                 "-DGRAPHICS_RUNTIME=${PIXIE_TEST_GRAPHICS_RUNTIME}" "-DTOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}"
                 -DCAPI_TEST=$<TARGET_FILE:capi-test> -P ${CMAKE_CURRENT_SOURCE_DIR}/project-code/ProjectCodeTest.cmake)

add_test(NAME project-code-preserving-generation
    COMMAND "${CMAKE_COMMAND}"
        "-DENGINE=${PROJECT_SOURCE_DIR}"
        "-DWORK=${CMAKE_CURRENT_BINARY_DIR}/project-code-preserving-generation/$<CONFIG>"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/project-code/PreservingGeneration.cmake")
set_tests_properties(project-code-preserving-generation PROPERTIES TIMEOUT 120 LABELS "project-code;source")

if(WIN32 AND TARGET pixie-export)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME player-command-parity COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/capture/qualify_command_parity.py")
    add_test(NAME player-profiles COMMAND Python3::Interpreter
        "${CMAKE_CURRENT_SOURCE_DIR}/capture/qualify_profiles.py"
        --cmake "${CMAKE_COMMAND}" --generator "${CMAKE_GENERATOR}"
        --work "${CMAKE_CURRENT_BINARY_DIR}/player-profiles/$<CONFIG>")
    set_tests_properties(player-command-parity player-profiles PROPERTIES TIMEOUT 120 LABELS player)
    if(CMAKE_GENERATOR MATCHES "Ninja")
        get_filename_component(pixie_ninja_dir "${CMAKE_MAKE_PROGRAM}" DIRECTORY)
        set_tests_properties(player-profiles PROPERTIES ENVIRONMENT_MODIFICATION
            "PATH=path_list_prepend:${pixie_ninja_dir}")
    endif()
    add_test(NAME export-fixture-cleanup
        COMMAND Python3::Interpreter -B "${CMAKE_CURRENT_SOURCE_DIR}/export/test_export_fixtures.py"
            --work "${CMAKE_CURRENT_BINARY_DIR}/export-fixtures/$<CONFIG>")
    set_tests_properties(export-fixture-cleanup PROPERTIES TIMEOUT 45 LABELS "export;producer")
    # Installed export tests receive an explicit paired SDK outside the producer build.
    add_test(NAME export-producer-refusals
        COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/export/qualify_export.py"
            --producer-refusals --exporter $<TARGET_FILE:pixie-export>
            --work "${CMAKE_CURRENT_BINARY_DIR}/export-producer/$<CONFIG>")
    set_tests_properties(export-producer-refusals PROPERTIES TIMEOUT 300 LABELS "export;producer")
endif()
