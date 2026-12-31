cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/resolver.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_scene_assets/resolver.hpp)
add_library(keke_scene_assets STATIC ${module_source_files})
set_generic_compiler_options(keke_scene_assets PRIVATE)
target_link_libraries(keke_scene_assets PUBLIC keke_scene
                                               keke_assets)
target_include_directories(keke_scene_assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_scene_assets PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
