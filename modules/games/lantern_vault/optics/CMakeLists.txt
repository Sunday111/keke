cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/paths.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_lantern_vault_optics/optics.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_lantern_vault_optics/paths.hpp)
add_library(keke_lantern_vault_optics STATIC ${module_source_files})
set_generic_compiler_options(keke_lantern_vault_optics PRIVATE)
target_link_libraries(keke_lantern_vault_optics PUBLIC keke_game)
target_include_directories(keke_lantern_vault_optics PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_lantern_vault_optics PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
