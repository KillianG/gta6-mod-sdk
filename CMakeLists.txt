cmake_minimum_required(VERSION 3.24)
project(victory_mod_sdk LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.4
    GIT_SHALLOW TRUE
)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(minhook imgui)

add_library(victory_mod_host SHARED
    src/host.cpp
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp
)
target_include_directories(victory_mod_host PRIVATE
    include
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_compile_definitions(victory_mod_host PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(victory_mod_host PRIVATE /W4 /EHsc)
target_link_libraries(victory_mod_host PRIVATE minhook d3dcompiler)
set_target_properties(victory_mod_host PROPERTIES OUTPUT_NAME "gta6-mod-sdk")

# VIctory (v2026.11.29.01 and later) loads every DLL in %LOCALAPPDATA%/victory/mods. Each build
# installs the host there and the mods in its gta6-mod-sdk subfolder, which the host loads.
file(TO_CMAKE_PATH "$ENV{LOCALAPPDATA}" gta6_local_app_data)
set(GTA6_MOD_SDK_DEPLOY_DIR "${gta6_local_app_data}/victory/mods" CACHE PATH "VIctory's mods folder")
option(GTA6_MOD_SDK_DEPLOY "Install the host and mods into GTA6_MOD_SDK_DEPLOY_DIR after each build" ON)
set(GTA6_MOD_SDK_MODS_DIR "${GTA6_MOD_SDK_DEPLOY_DIR}/gta6-mod-sdk")

function(gta6_mod_sdk_deploy target destination)
    if(GTA6_MOD_SDK_DEPLOY)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} "-DSRC=$<TARGET_FILE:${target}>"
                "-DDST=${destination}/$<TARGET_FILE_NAME:${target}>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/deploy.cmake"
            VERBATIM)
    endif()
endfunction()

gta6_mod_sdk_deploy(victory_mod_host "${GTA6_MOD_SDK_DEPLOY_DIR}")

add_library(cheat_menu_mod SHARED examples/cheat_menu/mod.cpp)
target_include_directories(cheat_menu_mod PRIVATE include)
target_compile_definitions(cheat_menu_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(cheat_menu_mod PRIVATE /W4 /EHsc)
set_target_properties(cheat_menu_mod PROPERTIES OUTPUT_NAME "CheatMenuMod")

gta6_mod_sdk_deploy(cheat_menu_mod "${GTA6_MOD_SDK_MODS_DIR}")
