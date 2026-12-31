cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/application.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_app/application.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_app/host.hpp)
add_library(keke_app STATIC ${module_source_files})
set_generic_compiler_options(keke_app PRIVATE)
target_link_libraries(keke_app PUBLIC keke_klvk
                                      keke_scene)
target_link_libraries(keke_app PRIVATE keke_scene_assets)
target_include_directories(keke_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
