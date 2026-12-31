cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/draw.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/switchyard.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/yard.hpp)
add_library(switchyard STATIC ${module_source_files})
set_generic_compiler_options(switchyard PRIVATE)
target_link_libraries(switchyard PUBLIC keke_game
                                        keke_world)
target_include_directories(switchyard PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(switchyard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
add_custom_target(switchyard_copy_files ALL
    COMMAND ${Python3_EXECUTABLE} "${YAE_SUPPORT_ROOT}/scripts/stage_directories.py"
            --destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/content"
            --destination-root "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/content"
            --manifest "${YAE_STAGING_ROOT}/content/switchyard_copy_files.manifest"
            --active-manifests "${YAE_STAGING_PLAN}"
    COMMENT "stage content of switchyard"
    VERBATIM)
add_dependencies(switchyard_copy_files yae_reconcile_staging)
add_dependencies(switchyard switchyard_copy_files)
