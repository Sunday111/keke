cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_example_support/canvas.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_example_support/mode.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_example_support/settings.hpp)
add_library(keke_example_support INTERFACE ${module_source_files})
set_generic_compiler_options(keke_example_support INTERFACE)
target_link_libraries(keke_example_support INTERFACE keke_game)
target_include_directories(keke_example_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_example_support INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
