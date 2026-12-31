cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(lantern_vault_editor ${module_source_files})
set_generic_compiler_options(lantern_vault_editor PRIVATE)
target_link_libraries(lantern_vault_editor PRIVATE keke_editor
                                                   keke_desktop
                                                   lantern_vault)
target_include_directories(lantern_vault_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(lantern_vault_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(lantern_vault_editor)
