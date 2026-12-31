cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/lantern_vault.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/optics.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_lantern_vault_example/light_paths.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_lantern_vault_example/paths.hpp)
add_library(keke_lantern_vault_example STATIC ${module_source_files})
set_generic_compiler_options(keke_lantern_vault_example PRIVATE)
target_link_libraries(keke_lantern_vault_example PUBLIC keke_game
                                                        keke_world)
target_link_libraries(keke_lantern_vault_example PRIVATE keke_spatial_3d)
target_include_directories(keke_lantern_vault_example PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_lantern_vault_example PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
add_custom_target(keke_lantern_vault_example_copy_files ALL
    COMMAND ${Python3_EXECUTABLE} "${YAE_SUPPORT_ROOT}/scripts/stage_directories.py"
            --destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/content"
            --destination-root "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/content"
            --manifest "${YAE_STAGING_ROOT}/content/keke_lantern_vault_example_copy_files.manifest"
            --active-manifests "${YAE_STAGING_PLAN}"
    COMMENT "stage content of keke_lantern_vault_example"
    VERBATIM)
add_dependencies(keke_lantern_vault_example_copy_files yae_reconcile_staging)
add_dependencies(keke_lantern_vault_example keke_lantern_vault_example_copy_files)
