cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/asset_files.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/asset_files.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/catalogue.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_assets/catalogue.hpp)
add_library(keke_assets STATIC ${module_source_files})
set_generic_compiler_options(keke_assets PRIVATE)
target_link_libraries(keke_assets PUBLIC keke_storage)
target_link_libraries(keke_assets PRIVATE keke_import
                                          nlohmann_json
                                          klvk_image)
target_include_directories(keke_assets PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_assets PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
