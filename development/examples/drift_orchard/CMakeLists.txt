cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/art.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/game.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/orchard.hpp)
add_library(drift_orchard STATIC ${module_source_files})
set_generic_compiler_options(drift_orchard PRIVATE)
target_link_libraries(drift_orchard PUBLIC keke_game
                                           keke_world)
target_link_libraries(drift_orchard PRIVATE keke_spatial_2d)
target_include_directories(drift_orchard PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(drift_orchard PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
add_custom_target(drift_orchard_copy_files ALL
    COMMAND ${Python3_EXECUTABLE} "${YAE_SUPPORT_ROOT}/scripts/stage_directories.py"
            --destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/content"
            --destination-root "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/content"
            --manifest "${YAE_STAGING_ROOT}/content/drift_orchard_copy_files.manifest"
            --active-manifests "${YAE_STAGING_PLAN}"
    COMMENT "stage content of drift_orchard"
    VERBATIM)
add_dependencies(drift_orchard_copy_files yae_reconcile_staging)
add_dependencies(drift_orchard drift_orchard_copy_files)
