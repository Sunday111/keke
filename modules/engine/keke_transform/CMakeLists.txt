cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/transform.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_transform/transform.hpp)
add_library(keke_transform STATIC ${module_source_files})
set_generic_compiler_options(keke_transform PRIVATE)
target_link_libraries(keke_transform PUBLIC keke_core)
target_include_directories(keke_transform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_transform PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
