cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/world.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_world/world.hpp)
add_library(keke_world STATIC ${module_source_files})
set_generic_compiler_options(keke_world PRIVATE)
target_link_libraries(keke_world PUBLIC keke_core
                                        keke_transform)
target_include_directories(keke_world PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_world PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
