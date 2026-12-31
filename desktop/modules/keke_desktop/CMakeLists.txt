cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/application.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_desktop/application.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_desktop/host.hpp)
add_library(keke_desktop STATIC ${module_source_files})
set_generic_compiler_options(keke_desktop PRIVATE)
target_link_libraries(keke_desktop PUBLIC keke_klvk
                                          keke_scene)
target_include_directories(keke_desktop PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_desktop PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
