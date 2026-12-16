cmake_minimum_required(VERSION 3.20)  # Jolt's own CMake needs 3.20

project(VulkanRenderer LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ccache, if it's installed: a file compiled before with the same flags comes
# out of its cache, so rebuilds after small changes (and after a reconfigure)
# take seconds.
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
  set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
  set(CMAKE_C_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Find Dependencies
find_package(Vulkan REQUIRED)
find_package(glfw3 REQUIRED)
find_package(glm CONFIG REQUIRED)
find_package(assimp REQUIRED)
find_package(spdlog REQUIRED)
find_package(Threads REQUIRED)

# meshoptimizer — mesh simplification for LOD generation
include(FetchContent)
FetchContent_Declare(
  meshoptimizer
  GIT_REPOSITORY https://github.com/zeux/meshoptimizer.git
  GIT_TAG        v0.21
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(meshoptimizer)

# Dear ImGui (docking branch) — overlay UI
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG        docking
  GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(imgui)

add_library(imgui_lib STATIC
  ${imgui_SOURCE_DIR}/imgui.cpp
  ${imgui_SOURCE_DIR}/imgui_draw.cpp
  ${imgui_SOURCE_DIR}/imgui_tables.cpp
  ${imgui_SOURCE_DIR}/imgui_widgets.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_vulkan.cpp
  ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
)
target_include_directories(imgui_lib PUBLIC
  ${imgui_SOURCE_DIR}
  ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui_lib PUBLIC Vulkan::Vulkan glfw)

# Jolt Physics, the one engine we don't write ourselves. Its options are plain
# variables set before FetchContent_MakeAvailable (its option() calls keep
# them, policy CMP0077). Its samples and tests only build when Jolt is the
# top-level project, so they're off already.
set(ENABLE_INSTALL OFF)
# The GPU compute backends are for Jolt's hair simulation. We have no hair.
set(JPH_USE_VK OFF)
set(JPH_USE_DX12 OFF)
set(JPH_USE_MTL OFF)
set(JPH_USE_CPU_COMPUTE OFF)
# Our own timers measure the step, and we don't use Jolt's ObjectStream file
# format.
set(PROFILER_IN_DEBUG_AND_RELEASE OFF)
set(ENABLE_OBJECT_STREAM OFF)
# On in Debug and Release for the F2 collision-shape view. A shipping build
# should turn it off, it adds a few branches to Jolt's narrow phase.
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE ON)
# -Werror on code we don't own breaks the build with every new gcc warning.
set(ENABLE_ALL_WARNINGS OFF)
# Debug symbols only in Debug. In Release they just cost build RAM.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  set(GENERATE_DEBUG_SYMBOLS ON)
else()
  set(GENERATE_DEBUG_SYMBOLS OFF)
endif()
# Link-time optimization for Jolt, off by default: its link step runs several
# compiler processes at once, which this machine's RAM doesn't like. With
# Makefiles and --parallel 2 gcc keeps it to two. Jolt's objects then need LTO
# on our side as well to link.
option(HELIORA_JOLT_LTO "Build Jolt (and the game) with link-time optimization" OFF)
set(INTERPROCEDURAL_OPTIMIZATION ${HELIORA_JOLT_LTO})
if(HELIORA_JOLT_LTO)
  set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
endif()
# Jolt adds -mavx2 -mfma (PUBLIC) to everything that links it, so the game
# needs a CPU with AVX2 and FMA.
FetchContent_Declare(
  JoltPhysics
  GIT_REPOSITORY https://github.com/jrouwe/JoltPhysics.git
  GIT_TAG        v5.6.0
  GIT_SHALLOW    TRUE
  SOURCE_SUBDIR  Build
)
FetchContent_MakeAvailable(JoltPhysics)

# The engine in layers, one static library each, every layer seeing only the
# headers of the layers below it (its own include/<layer> is PUBLIC, and
# linking a lower layer brings that one's along). So a lower layer can't even
# include a higher one's header: the build keeps the order.
#
#   core         maths, files, input, settings, the camera
#   physics      Jolt behind PhysicsWorld, blasts, the physics gun's maths
#   destruction  pre-cut pieces, their links, weight, rubble
#   world        scenes, the scene graph, terrain, scattering, prefabs
#   character    skeletons, clips, the animator, movement, controllers
#   audio        the mixer and the sound device
#   render       Vulkan: device, passes, models, textures, profiling
#   editor       ImGui panels, selection, undo, the gizmo
#   engine       the VulkanRenderer class that still ties them together,
#                and main (the executable)
#
# Sources are found per folder (CONFIGURE_DEPENDS re-globs on a build).
function(heliora_layer name)
  file(GLOB_RECURSE layer_sources CONFIGURE_DEPENDS
       ${CMAKE_CURRENT_SOURCE_DIR}/src/${name}/*.cpp)
  add_library(heliora_${name} STATIC ${layer_sources})
  target_include_directories(heliora_${name} PUBLIC
          ${CMAKE_CURRENT_SOURCE_DIR}/include/${name})
endfunction()

heliora_layer(core)
# Vulkan-style depth [0,1] for all glm projection matrices. PUBLIC so every
# layer, the game and the tests build glm's projections the same way.
target_compile_definitions(heliora_core PUBLIC GLM_FORCE_DEPTH_ZERO_TO_ONE)
target_link_libraries(heliora_core PUBLIC glm::glm glfw PRIVATE spdlog::spdlog)

heliora_layer(physics)
# Jolt is PUBLIC so everything above gets the same Jolt defines and CPU flags.
target_link_libraries(heliora_physics PUBLIC heliora_core Jolt PRIVATE spdlog::spdlog)
# PhysicsWorld.cpp subclasses Jolt's debug renderer, and Jolt is built with
# -fno-rtti, so it has no typeinfo for that base class to link against.
set_source_files_properties(src/physics/PhysicsWorld.cpp PROPERTIES
        COMPILE_OPTIONS -fno-rtti)

heliora_layer(destruction)
target_link_libraries(heliora_destruction PUBLIC heliora_core PRIVATE spdlog::spdlog)

heliora_layer(world)
target_link_libraries(heliora_world PUBLIC heliora_physics heliora_destruction
        PRIVATE spdlog::spdlog meshoptimizer)

heliora_layer(character)
target_link_libraries(heliora_character PUBLIC heliora_world PRIVATE spdlog::spdlog)
if(TARGET assimp::assimp)
        target_link_libraries(heliora_character PRIVATE assimp::assimp)
else()
        target_include_directories(heliora_character PRIVATE ${ASSIMP_INCLUDE_DIRS})
        target_link_libraries(heliora_character PRIVATE ${ASSIMP_LIBRARIES})
endif()

heliora_layer(audio)
target_link_libraries(heliora_audio PUBLIC heliora_core PRIVATE spdlog::spdlog ${CMAKE_DL_LIBS})
# miniaudio (step 1.5c), one header plus stb_vorbis, built in AudioDevice.cpp
# only; it opens the system's sound libraries at run time, hence dl.
target_include_directories(heliora_audio SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniaudio)
set_source_files_properties(src/audio/AudioDevice.cpp PROPERTIES COMPILE_OPTIONS "-w")

heliora_layer(render)
target_link_libraries(heliora_render PUBLIC heliora_character Vulkan::Vulkan
        PRIVATE spdlog::spdlog meshoptimizer Threads::Threads)
if(TARGET assimp::assimp)
        target_link_libraries(heliora_render PRIVATE assimp::assimp)
else()
        target_include_directories(heliora_render PRIVATE ${ASSIMP_INCLUDE_DIRS})
        target_link_libraries(heliora_render PRIVATE ${ASSIMP_LIBRARIES})
endif()

heliora_layer(editor)
target_link_libraries(heliora_editor PUBLIC heliora_render heliora_audio imgui_lib
        PRIVATE spdlog::spdlog)

# The executable: the engine class and main.
file(GLOB_RECURSE ENGINE_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/src/engine/*.cpp)
add_executable(${PROJECT_NAME} ${ENGINE_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include/engine)
target_link_libraries(${PROJECT_NAME} PRIVATE
        heliora_editor
        spdlog::spdlog
        Threads::Threads
        meshoptimizer
)
if(TARGET assimp::assimp)
        target_link_libraries(${PROJECT_NAME} PRIVATE assimp::assimp)
else()
        target_include_directories(${PROJECT_NAME} PRIVATE ${ASSIMP_INCLUDE_DIRS})
        target_link_libraries(${PROJECT_NAME} PRIVATE ${ASSIMP_LIBRARIES})
endif()

# tools/clip_survey (step 1.6): every animation clip measured and drawn, to
# pick one for each move; run by hand: cmake --build build --target clip_survey
add_executable(clip_survey EXCLUDE_FROM_ALL tools/clip_survey/main.cpp)
target_link_libraries(clip_survey PRIVATE heliora_character)

# Tests: no GPU needed. Run with `ctest --test-dir build --output-on-failure`.
enable_testing()
add_executable(heliora_tests
        tests/main.cpp
        tests/AnimationClipTests.cpp
        tests/AssetImportTests.cpp
        tests/CharacterAnimatorTests.cpp
        tests/CharacterMovementTests.cpp
        tests/CharacterRosterTests.cpp
        tests/CharacterFileTests.cpp
        tests/CharacterSettingsTests.cpp
        tests/ControlsTests.cpp
        tests/EditHistoryTests.cpp
        tests/FixedStepTests.cpp
        tests/BreakGraphTests.cpp
        tests/FractureTests.cpp
        tests/FrustumTests.cpp
        tests/GizmoTests.cpp
        tests/PhysicsCharacterTests.cpp
        tests/PhysicsWorldTests.cpp
        tests/PickingTests.cpp
        tests/PlayerStartTests.cpp
        tests/PlayerControllerTests.cpp
        tests/PoseBlendTests.cpp
        tests/PrefabTests.cpp
        tests/PrimitiveMeshTests.cpp
        tests/SceneNodeTests.cpp
        tests/ScenePhysicsTests.cpp
        tests/SceneViewportTests.cpp
        tests/SceneTests.cpp
        tests/TerrainTests.cpp
        tests/ScatterTests.cpp
        tests/MegascansTests.cpp
        tests/SettingsFileTests.cpp
        tests/SkeletonTests.cpp
        tests/SkinningTests.cpp
        tests/SpawningTests.cpp
        tests/ShadowCascadesTests.cpp
        tests/ThirdPersonCameraTests.cpp
        tests/ThumbnailsTests.cpp
        tests/RubbleTests.cpp
        tests/StressTests.cpp
        tests/BlastTests.cpp
        tests/SpringKickTests.cpp
        tests/PhysicsGrabTests.cpp
        tests/OutlinerTests.cpp
        tests/EditorSelectionTests.cpp
        tests/BrdfLutTests.cpp
        tests/EffectGeometryTests.cpp
        tests/ParticlesTests.cpp
        tests/InertializeTests.cpp
        tests/FootIkTests.cpp
        tests/AudioMixerTests.cpp
        tests/SoundSystemTests.cpp
)
# The tests only reach the Vulkan-free parts, but link the render and editor
# layers for the few pure files that live there (particles, shadow cascades,
# the outliner); a static library only pulls in the objects used.
target_link_libraries(heliora_tests PRIVATE heliora_editor)
# Tests that check the shipped data files read them from the source tree.
target_compile_definitions(heliora_tests PRIVATE HELIORA_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
add_test(NAME heliora_tests COMMAND heliora_tests)

message(STATUS "Vulkan SDK: ${Vulkan_INCLUDE_DIRS}")
