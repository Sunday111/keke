cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/cli.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/commands.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/edit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/scenario.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_cli/cli.hpp)
add_library(keke_cli STATIC ${module_source_files})
set_generic_compiler_options(keke_cli PRIVATE)
target_link_libraries(keke_cli PUBLIC keke_game)
target_link_libraries(keke_cli PRIVATE keke_scene_assets
                                       keke_scene
                                       clip
                                       keke_assets)
target_include_directories(keke_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
