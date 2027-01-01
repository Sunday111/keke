cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_game/fixed_input.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_game/game.hpp)
add_library(keke_game INTERFACE ${module_source_files})
set_generic_compiler_options(keke_game INTERFACE)
target_link_libraries(keke_game INTERFACE edt
                                          keke_transform)
target_include_directories(keke_game INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_game INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
