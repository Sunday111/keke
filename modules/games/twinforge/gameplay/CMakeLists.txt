cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/board.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/game.cpp)
add_library(keke_twinforge_example STATIC ${module_source_files})
set_generic_compiler_options(keke_twinforge_example PRIVATE)
target_link_libraries(keke_twinforge_example PUBLIC keke_game)
target_link_libraries(keke_twinforge_example PRIVATE keke_module
                                                     keke_example_support)
target_include_directories(keke_twinforge_example PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_twinforge_example PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
add_custom_target(keke_twinforge_example_copy_files ALL
    COMMAND ${Python3_EXECUTABLE} "${YAE_SUPPORT_ROOT}/scripts/stage_directories.py"
            --destination "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/content"
            --destination-root "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
            --source "${CMAKE_CURRENT_SOURCE_DIR}/content"
            --manifest "${YAE_STAGING_ROOT}/content/keke_twinforge_example_copy_files.manifest"
            --active-manifests "${YAE_STAGING_PLAN}"
    COMMENT "stage content of keke_twinforge_example"
    VERBATIM)
add_dependencies(keke_twinforge_example_copy_files yae_reconcile_staging)
add_dependencies(keke_twinforge_example keke_twinforge_example_copy_files)
