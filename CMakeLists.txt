cmake_minimum_required(VERSION 3.24)
project(ombra_addons CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# Shaders are compiled to headers at build time. fxc ships with the Windows SDK;
# scripts/devenv.ps1 puts its x64 bin on PATH.
find_program(FXC fxc REQUIRED)

enable_testing()

# Copies an add-on's addon.json and icon.png beside its exe whenever they change, without linking
# the exe again.
function(copy_manifest target source_dir out_dir)
    file(MAKE_DIRECTORY "${out_dir}")
    set(copies)
    foreach(name IN ITEMS addon.json icon.png)
        add_custom_command(
            OUTPUT "${out_dir}/${name}"
            COMMAND "${CMAKE_COMMAND}" -E copy "${source_dir}/${name}" "${out_dir}/${name}"
            DEPENDS "${source_dir}/${name}"
            COMMENT "${target}: ${name}"
            VERBATIM)
        list(APPEND copies "${out_dir}/${name}")
    endforeach()
    add_custom_target(${target}-manifest DEPENDS ${copies})
    add_dependencies(${target} ${target}-manifest)
endfunction()

# --- Motion blur -------------------------------------------------------------------------------
set(MB "${CMAKE_CURRENT_SOURCE_DIR}/motion-blur")
set(MB_OUT "${CMAKE_CURRENT_BINARY_DIR}/motion-blur")
set(MB_GEN "${CMAKE_CURRENT_BINARY_DIR}/generated/motion-blur")
file(MAKE_DIRECTORY "${MB_GEN}")
set(MB_SHADERS)
foreach(stage IN ITEMS vs ps)
    string(TOUPPER "${stage}" STAGE)
    set(out "${MB_GEN}/blend_${stage}.h")
    add_custom_command(
        OUTPUT "${out}"
        COMMAND "${FXC}" /nologo /O3 /T ${stage}_4_0 /E ${STAGE}Main /Vn kBlend${STAGE} /Fh "${out}" "${MB}/blend.hlsl"
        DEPENDS "${MB}/blend.hlsl"
        COMMENT "fxc blend.hlsl (${stage})"
        VERBATIM)
    list(APPEND MB_SHADERS "${out}")
endforeach()

# The add-on folder `ombra addon dev` links: build/<config>/motion-blur, holding addon.json and
# the exe.
add_executable(motion-blur WIN32 "${MB}/main.cpp" "${MB}/blur_plan.h" ${MB_SHADERS})
target_include_directories(motion-blur PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk" "${MB_GEN}")
set_target_properties(motion-blur PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${MB_OUT}")
copy_manifest(motion-blur "${MB}" "${MB_OUT}")

add_executable(motion-blur-tests "${MB}/tests.cpp")
add_test(NAME motion-blur COMMAND motion-blur-tests)

# --- Game events -------------------------------------------------------------------------------
set(GE "${CMAKE_CURRENT_SOURCE_DIR}/game-events")
set(GE_OUT "${CMAKE_CURRENT_BINARY_DIR}/game-events")
add_executable(game-events WIN32 "${GE}/main.cpp" "${GE}/cs2_events.h")
target_include_directories(game-events PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(game-events PRIVATE OMBRA_NO_FRAME_PASS)
set_target_properties(game-events PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${GE_OUT}")
copy_manifest(game-events "${GE}" "${GE_OUT}")

add_executable(game-events-tests "${GE}/tests.cpp" "${GE}/cs2_events.h")
target_include_directories(game-events-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(game-events-tests PRIVATE OMBRA_NO_FRAME_PASS)
add_test(NAME game-events COMMAND game-events-tests)

# --- Performance overlay -----------------------------------------------------------------------
set(PF "${CMAKE_CURRENT_SOURCE_DIR}/performance")
set(PF_OUT "${CMAKE_CURRENT_BINARY_DIR}/performance")
add_executable(performance WIN32 "${PF}/main.cpp" "${PF}/overlay_line.h")
target_include_directories(performance PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(performance PRIVATE OMBRA_NO_FRAME_PASS)
set_target_properties(performance PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PF_OUT}")
copy_manifest(performance "${PF}" "${PF_OUT}")

add_executable(performance-tests "${PF}/tests.cpp" "${PF}/overlay_line.h")
target_include_directories(performance-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(performance-tests PRIVATE OMBRA_NO_FRAME_PASS)
add_test(NAME performance COMMAND performance-tests)

# --- Mini player ---------------------------------------------------------------------------------
set(MP "${CMAKE_CURRENT_SOURCE_DIR}/mini-player")
set(MP_OUT "${CMAKE_CURRENT_BINARY_DIR}/mini-player")
add_executable(mini-player WIN32 "${MP}/main.cpp" "${MP}/player.h" "${MP}/cover.h")
target_include_directories(mini-player PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(mini-player PRIVATE OMBRA_NO_FRAME_PASS)
set_target_properties(mini-player PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${MP_OUT}")
copy_manifest(mini-player "${MP}" "${MP_OUT}")

# To try it beside a player of your own: a build that sees only the app with this id. In a build folder of
# its own, as build.ps1 always clears it.
set(MINI_PLAYER_ONLY_APP "" CACHE STRING "The one app the mini player looks at; empty for all")
if(MINI_PLAYER_ONLY_APP)
    target_compile_definitions(mini-player PRIVATE "MINI_PLAYER_ONLY_APP=L\"${MINI_PLAYER_ONLY_APP}\"")
endif()

add_executable(mini-player-tests "${MP}/tests.cpp" "${MP}/player.h" "${MP}/cover.h")
target_include_directories(mini-player-tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
target_compile_definitions(mini-player-tests PRIVATE OMBRA_NO_FRAME_PASS)
add_test(NAME mini-player COMMAND mini-player-tests)
