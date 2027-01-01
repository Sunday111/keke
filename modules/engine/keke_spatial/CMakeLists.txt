cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_spatial/space.hpp)
add_library(keke_spatial INTERFACE ${module_source_files})
set_generic_compiler_options(keke_spatial INTERFACE)
target_link_libraries(keke_spatial INTERFACE keke_world)
target_include_directories(keke_spatial INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_spatial INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
