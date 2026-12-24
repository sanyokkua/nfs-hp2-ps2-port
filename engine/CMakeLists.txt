# NFS Hot Pursuit 2 for Mac: the PS2 game (SLUS-20362) on Apple Silicon. GPL-3.0-or-later.
#
# Builds the runtime (ps2/, games/hp2/ and what is left of ZloiKILLER's nfshp2-port-win 0.14 in recomp/) with the game's code as C++ (work/recomp/gen, made by tools/gen.sh from your disc) and the macOS host (src/mac/).
#
#   tools/build_release.sh                 # gen + configure + build into build/release
#   cmake -S engine -B build/release -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build build/release
#   ctest --test-dir build/release         # ee_test; demo replays with -DHP2_DEMO_TESTS=ON (minutes)
cmake_minimum_required(VERSION 3.24)
set(CMAKE_OSX_DEPLOYMENT_TARGET 15.0 CACHE STRING "the oldest macOS the game runs on")
project(nfs_hp2 C CXX OBJCXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(REPO ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(RT ${CMAKE_CURRENT_SOURCE_DIR}/recomp/runtime)
set(GEN ${CMAKE_CURRENT_SOURCE_DIR}/work/recomp/gen)
set(MAC ${CMAKE_CURRENT_SOURCE_DIR}/src/mac)
file(GLOB GEN_SOURCES CONFIGURE_DEPENDS ${GEN}/*.cpp)
if(NOT GEN_SOURCES)
    message(FATAL_ERROR "${GEN} is empty: run tools/gen.sh first (it translates your disc's program to C++)")
endif()

# The runtime files: one list with the players' build (src/mac/sources.txt, mac/build_game.sh). The headless build has no window,
# renderer or sound of its own: it has the runtime (engine/recomp) alone, without native_vk, and
# takes nfshp2-web's null backends.
file(STRINGS src/mac/sources.txt HP2_SOURCES REGEX "^[^#]")
set(RT_COMMON ${HP2_SOURCES})
list(FILTER RT_COMMON INCLUDE REGEX "^(engine/recomp|engine/ps2|games/hp2/)")
list(FILTER RT_COMMON EXCLUDE REGEX "metal/|options|key_sync")
list(TRANSFORM HP2_SOURCES PREPEND ${REPO}/)
list(TRANSFORM RT_COMMON PREPEND ${REPO}/)

# EE floats: the runtime models the EE's rounding itself; the host must not fuse a*b+c (arm64 clang does by default)
set(HP2_FLAGS -w -fno-strict-aliasing -ffp-contract=off -frounding-math -include ${MAC}/web/compat_posix.h)
set(HP2_INCLUDES ${MAC} ${MAC}/web ${RT} ${REPO}/engine/ps2 ${REPO}/engine/ps2/metal ${REPO}/games/hp2 ${GEN})
set_source_files_properties(${RT}/native_movie.cpp PROPERTIES COMPILE_OPTIONS -fwrapv)
# the generated code: big, flat functions; -O1 keeps the compile in minutes (as the reference builds)
set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS -O1)

add_library(hp2_gen OBJECT ${GEN_SOURCES})
target_compile_options(hp2_gen PRIVATE ${HP2_FLAGS})
target_include_directories(hp2_gen PRIVATE ${HP2_INCLUDES})

# ---- hp2_headless: no picture, sound pulled in real time and thrown away (tools/demo_check.sh) ----
add_executable(hp2_headless ${RT_COMMON} ${MAC}/web/native_null.cpp
               ${MAC}/web/host_native.cpp ${MAC}/headless_stubs.cpp $<TARGET_OBJECTS:hp2_gen>)
target_compile_options(hp2_headless PRIVATE ${HP2_FLAGS})
target_include_directories(hp2_headless PRIVATE ${HP2_INCLUDES})

# ---- tests ----
enable_testing()
add_executable(ee_test ${REPO}/engine/ps2/tests/ee_test.cpp ${REPO}/engine/ps2/ee_float.cpp ${REPO}/engine/ps2/workers.cpp ${REPO}/games/hp2/view_test.cpp)
target_compile_options(ee_test PRIVATE -O2 -ffp-contract=off -frounding-math)
target_include_directories(ee_test PRIVATE ${REPO}/engine/ps2 ${REPO}/games/hp2)
add_test(NAME ee COMMAND ee_test)
add_executable(library_test ${REPO}/engine/ps2/tests/library_test.cpp)
foreach(f ee_core ee_float workers hardware library memory_card disc spu2)
    target_sources(library_test PRIVATE ${REPO}/engine/ps2/${f}.cpp)
endforeach()
target_compile_options(library_test PRIVATE -O2 -ffp-contract=off -frounding-math)
target_include_directories(library_test PRIVATE ${REPO}/engine/ps2)
add_test(NAME library COMMAND library_test)
option(HP2_DEMO_TESTS "replay the game's 5 attract demos (needs game/extracted; minutes)" OFF)
if(HP2_DEMO_TESTS)
    add_test(NAME demo_replays COMMAND ${REPO}/tools/demo_check.sh $<TARGET_FILE:hp2_headless>)
    set_tests_properties(demo_replays PROPERTIES TIMEOUT 900)
endif()

# ---- hp2: the game (SDL3 window and sound, Metal) ----
# SDL3 and the headers as the players get them: tools/deps.sh (macOS 15+)
set(HP2_DEPS ${REPO}/build/deps CACHE PATH "tools/deps.sh's output")
if(NOT EXISTS ${HP2_DEPS}/lib/libSDL3.0.dylib)
    message(FATAL_ERROR "run tools/deps.sh first (${HP2_DEPS})")
endif()
find_program(GLSLANG glslangValidator REQUIRED)
set(SHADER_DIR ${RT}/shaders)
set(SHADER_OUT ${CMAKE_CURRENT_BINARY_DIR}/shaders)
set(SHADER_HEADERS)
# name: the header's name (<name>.spv.h); source; defines
function(hp2_shader name source)
    set(out ${SHADER_OUT}/${name}.spv.h)
    add_custom_command(OUTPUT ${out}
        COMMAND ${CMAKE_COMMAND} -E make_directory ${SHADER_OUT}
        COMMAND ${GLSLANG} -V --target-env vulkan1.1 ${ARGN} -x -o ${out}.words ${SHADER_DIR}/${source}
        COMMAND ${CMAKE_COMMAND} -DIN=${out}.words -DOUT=${out} -P ${MAC}/spv_wrap.cmake
        DEPENDS ${SHADER_DIR}/${source} ${SHADER_DIR}/smaa/common.glsl ${SHADER_DIR}/smaa/SMAA.hlsl
        COMMENT "glslang ${name}" VERBATIM)
    set(SHADER_HEADERS ${SHADER_HEADERS} ${out} PARENT_SCOPE)
endfunction()
foreach(s native.vert native.frag native_fold.vert native_fold.frag native_post.vert native_post.frag native_restore.frag native_grade.frag
          native_opaque.frag native_extra.frag native_shadow.frag native_ao.frag native_ao_apply.frag native_smaa_edge.vert
          native_smaa_edge.frag native_smaa_weight.vert native_smaa_weight.frag native_smaa_blend.vert native_smaa_blend.frag)
    hp2_shader(${s} ${s})
endforeach()
hp2_shader(clip_native.vert native.vert -DCLIP_FAR)
hp2_shader(clip_native.frag native.frag -DCLIP_FAR)
hp2_shader(soft_native.frag native.frag -DSOFT)
hp2_shader(ms_native_shadow.frag native_shadow.frag -DMSAA)
add_custom_target(hp2_shaders DEPENDS ${SHADER_HEADERS})

# The settings menu (overlay/, the porting kit's): its include folders and its font as text come from overlay.cmake, its files are in
# sources.txt (mac/build_game.sh makes the same font file with xxd -i).
file(STRINGS ${REPO}/VERSION OVERLAY_PORT_VERSION LIMIT_COUNT 1)
option(OVERLAY_BUILD_TESTS "the settings menu's own tests" ON)
set(OVERLAY_BACKEND metal)
include(${REPO}/overlay/overlay.cmake)

set(METAL ${REPO}/engine/ps2/metal)
set_source_files_properties(${METAL}/pipelines.mm PROPERTIES OBJECT_DEPENDS "${METAL}/picture.metal;${METAL}/smaa/smaa.metal")
set(HP2_FRAMEWORKS "-framework Metal" "-framework QuartzCore" "-framework Foundation" "-framework CoreGraphics")
add_executable(hp2 ${HP2_SOURCES} $<TARGET_OBJECTS:hp2_gen>)
target_compile_options(hp2 PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_compile_options(hp2 PRIVATE ${HP2_FLAGS})
target_compile_definitions(hp2 PRIVATE HP2_HOST_MAIN OVERLAY_PREFIX="HP2" ${OVERLAY_DEFINITIONS})
target_include_directories(hp2 PRIVATE ${HP2_INCLUDES} ${OVERLAY_INCLUDE_DIRS} ${HP2_DEPS}/include)
target_link_libraries(hp2 PRIVATE ${HP2_DEPS}/lib/libSDL3.0.dylib ${HP2_FRAMEWORKS})
set_target_properties(hp2 PROPERTIES BUILD_RPATH "${HP2_DEPS}/lib" INSTALL_RPATH "@executable_path/../Frameworks")
target_link_options(hp2 PRIVATE -Wl,-rpath,@executable_path/../Frameworks)

# The game with the Vulkan renderer: what the Metal one's pictures are compared with, till it is gone
set(HP2_VK_SOURCES ${HP2_SOURCES})
list(FILTER HP2_VK_SOURCES EXCLUDE REGEX "metal")
add_executable(hp2_vk EXCLUDE_FROM_ALL ${HP2_VK_SOURCES} ${RT}/native_vk.cpp ${REPO}/overlay/vulkan/overlay_vulkan.cpp
               ${IMGUI_DIR}/backends/imgui_impl_vulkan.cpp $<TARGET_OBJECTS:hp2_gen>)
add_dependencies(hp2_vk hp2_shaders)
target_compile_options(hp2_vk PRIVATE ${HP2_FLAGS})
target_compile_definitions(hp2_vk PRIVATE HP2_HOST_MAIN OVERLAY_PREFIX="HP2" ${OVERLAY_DEFINITIONS} IMGUI_IMPL_VULKAN_NO_PROTOTYPES)
target_include_directories(hp2_vk PRIVATE ${HP2_INCLUDES} ${OVERLAY_INCLUDE_DIRS} ${SHADER_OUT} ${HP2_DEPS}/include)
target_link_libraries(hp2_vk PRIVATE ${HP2_DEPS}/lib/libSDL3.0.dylib)
set_target_properties(hp2_vk PROPERTIES BUILD_RPATH "${HP2_DEPS}/lib")

add_executable(picture_test ${REPO}/engine/ps2/tests/picture_test.mm ${METAL}/pipelines.mm ${METAL}/levels.cpp)
target_compile_options(picture_test PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
target_include_directories(picture_test PRIVATE ${METAL} ${RT})
target_link_libraries(picture_test PRIVATE ${HP2_FRAMEWORKS})
add_test(NAME picture COMMAND picture_test)

# ---- tests of the settings menu's table, its keys and the player's folders ----
add_executable(options_test ${REPO}/games/hp2/tests/options_test.cpp ${REPO}/games/hp2/options.cpp ${REPO}/games/hp2/key_sync.cpp
               ${MAC}/keys.cpp ${REPO}/games/hp2/settings.cpp ${OVERLAY_CORE_SOURCES})
target_compile_options(options_test PRIVATE ${HP2_FLAGS})
target_compile_definitions(options_test PRIVATE OVERLAY_PREFIX="HP2" OLD_SETTINGS="${REPO}/games/hp2/tests/settings_0.2.ini")
target_include_directories(options_test PRIVATE ${HP2_INCLUDES} ${OVERLAY_INCLUDE_DIRS} ${REPO}/games/hp2 ${HP2_DEPS}/include)
target_link_libraries(options_test PRIVATE ${HP2_DEPS}/lib/libSDL3.0.dylib)
set_target_properties(options_test PROPERTIES BUILD_RPATH "${HP2_DEPS}/lib")
add_test(NAME options_test COMMAND options_test)
add_executable(player_paths_test ${REPO}/games/hp2/tests/player_paths_test.cpp ${MAC}/player_paths.cpp)
target_include_directories(player_paths_test PRIVATE ${MAC} ${REPO}/overlay)
add_test(NAME player_paths_test COMMAND player_paths_test)
add_executable(even_step_test ${REPO}/games/hp2/tests/even_step_test.cpp)
target_include_directories(even_step_test PRIVATE ${MAC} ${REPO}/overlay)
add_test(NAME even_step_test COMMAND even_step_test)
add_executable(fps_meter_test ${REPO}/games/hp2/tests/fps_meter_test.cpp)
target_include_directories(fps_meter_test PRIVATE ${MAC})
add_test(NAME fps_meter_test COMMAND fps_meter_test)
