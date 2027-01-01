cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/conflicts.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(keke_scene_tests ${module_source_files})
set_generic_compiler_options(keke_scene_tests PRIVATE)
target_link_libraries(keke_scene_tests PRIVATE keke_scene)
target_include_directories(keke_scene_tests PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_scene_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(keke_scene_tests)
