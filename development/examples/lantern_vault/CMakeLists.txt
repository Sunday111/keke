cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/lantern_vault.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/optics.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/lantern_vault/light_paths.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/lantern_vault/paths.hpp)
add_library(lantern_vault STATIC ${module_source_files})
set_generic_compiler_options(lantern_vault PRIVATE)
target_link_libraries(lantern_vault PUBLIC keke_game
                                           keke_world)
target_link_libraries(lantern_vault PRIVATE keke_spatial_3d)
target_include_directories(lantern_vault PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(lantern_vault PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
add_custom_target(lantern_vault_copy_files ALL
    COMMAND ${Python3_EXECUTABLE} "${YAE_SUPPORT_ROOT}/scripts/stage_directories.py"
            --destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/content"
            --destination-root "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/content"
            --manifest "${YAE_STAGING_ROOT}/content/lantern_vault_copy_files.manifest"
            --active-manifests "${YAE_STAGING_PLAN}"
    COMMENT "stage content of lantern_vault"
    VERBATIM)
add_dependencies(lantern_vault_copy_files yae_reconcile_staging)
add_dependencies(lantern_vault lantern_vault_copy_files)
