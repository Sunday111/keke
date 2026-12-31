cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(switchyard_editor ${module_source_files})
set_generic_compiler_options(switchyard_editor PRIVATE)
target_link_libraries(switchyard_editor PRIVATE keke_editor
                                                keke_desktop
                                                switchyard)
target_include_directories(switchyard_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(switchyard_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(switchyard_editor)
