cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/module.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_module/module.hpp)
add_library(keke_module STATIC ${module_source_files})
set_generic_compiler_options(keke_module PRIVATE)
target_link_libraries(keke_module PUBLIC keke_core
                                         keke_scene)
target_include_directories(keke_module PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_module PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
include(${CMAKE_CURRENT_SOURCE_DIR}/projects.cmake)
