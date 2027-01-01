cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_core/type_id.hpp)
add_library(keke_core INTERFACE ${module_source_files})
set_generic_compiler_options(keke_core INTERFACE)
target_link_libraries(keke_core INTERFACE edt
                                          refl)
target_include_directories(keke_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
include(${CMAKE_CURRENT_SOURCE_DIR}/options.cmake)
