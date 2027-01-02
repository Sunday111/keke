cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/extension.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/light_paths.hpp)
add_library(keke_lantern_vault_example_editor_extension STATIC ${module_source_files})
set_generic_compiler_options(keke_lantern_vault_example_editor_extension PRIVATE)
target_link_libraries(keke_lantern_vault_example_editor_extension PRIVATE keke_lantern_vault_optics
                                                                          keke_editor)
target_include_directories(keke_lantern_vault_example_editor_extension PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_lantern_vault_example_editor_extension PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
