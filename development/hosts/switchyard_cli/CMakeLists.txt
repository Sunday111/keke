cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(switchyard_cli ${module_source_files})
set_generic_compiler_options(switchyard_cli PRIVATE)
target_link_libraries(switchyard_cli PRIVATE keke_cli
                                             switchyard)
target_include_directories(switchyard_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(switchyard_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(switchyard_cli)
