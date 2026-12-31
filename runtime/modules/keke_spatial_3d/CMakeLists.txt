cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_spatial_3d/spatial.hpp)
add_library(keke_spatial_3d INTERFACE ${module_source_files})
set_generic_compiler_options(keke_spatial_3d INTERFACE)
target_link_libraries(keke_spatial_3d INTERFACE keke_spatial)
target_include_directories(keke_spatial_3d INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_spatial_3d INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
