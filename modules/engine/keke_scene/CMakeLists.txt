cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/conflicts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/hierarchy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/scene.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/scene_file.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/scene_file.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/structure.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_scene/conflicts.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_scene/scene.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_scene/schema.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_scene/visuals.hpp)
add_library(keke_scene STATIC ${module_source_files})
set_generic_compiler_options(keke_scene PRIVATE)
target_link_libraries(keke_scene PUBLIC keke_storage
                                        keke_game
                                        nlohmann_json)
target_include_directories(keke_scene PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_scene PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
