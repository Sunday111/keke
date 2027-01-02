cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/commands.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/commands.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/editor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/editor_application.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/editor_assets.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/editor_host.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/editor_restart.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/hot_reload.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/hot_reload.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/play_history.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/player_process.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/prefab_review.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/reload_linux.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/reload_platform.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/rendering_panel.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/scene_camera.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/viewport.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/viewport.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_editor/command.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_editor/editor.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_editor/extension.hpp)
add_library(keke_editor STATIC ${module_source_files})
set_generic_compiler_options(keke_editor PRIVATE)
target_link_libraries(keke_editor PUBLIC keke_scene
                                         keke_module
                                         keke_klvk
                                         kiki)
target_link_libraries(keke_editor PRIVATE keke_scene_assets
                                          keke_app
                                          keke_assets
                                          klvk_rhi)
target_include_directories(keke_editor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
include(${CMAKE_CURRENT_SOURCE_DIR}/hot_reload.cmake)
