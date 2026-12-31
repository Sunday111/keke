cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(drift_orchard_editor ${module_source_files})
set_generic_compiler_options(drift_orchard_editor PRIVATE)
target_link_libraries(drift_orchard_editor PRIVATE keke_editor
                                                   keke_desktop
                                                   drift_orchard)
target_include_directories(drift_orchard_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(drift_orchard_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(drift_orchard_editor)
