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
set_target_properties(victory_mod_host PROPERTIES OUTPUT_NAME "VictoryModHost")

add_library(cheat_menu_mod SHARED examples/cheat_menu/mod.cpp)
target_include_directories(cheat_menu_mod PRIVATE include)
target_compile_definitions(cheat_menu_mod PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
target_compile_options(cheat_menu_mod PRIVATE /W4 /EHsc)
set_target_properties(cheat_menu_mod PROPERTIES OUTPUT_NAME "CheatMenuMod")

add_custom_command(TARGET cheat_menu_mod POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:victory_mod_host>/mods"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:cheat_menu_mod>"
        "$<TARGET_FILE_DIR:victory_mod_host>/mods/$<TARGET_FILE_NAME:cheat_menu_mod>"
)
