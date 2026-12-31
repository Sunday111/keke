cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/main.cpp)
add_executable(keke_drift_orchard_example_cli ${module_source_files})
set_generic_compiler_options(keke_drift_orchard_example_cli PRIVATE)
target_link_libraries(keke_drift_orchard_example_cli PRIVATE keke_cli
                                                             keke_drift_orchard_example)
target_include_directories(keke_drift_orchard_example_cli PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_drift_orchard_example_cli PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(keke_drift_orchard_example_cli)
