cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/directory_lock.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/json.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_storage/directory_lock.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/keke_storage/json.hpp)
add_library(keke_storage STATIC ${module_source_files})
set_generic_compiler_options(keke_storage PRIVATE)
target_link_libraries(keke_storage PUBLIC keke_core
                                          nlohmann_json)
target_include_directories(keke_storage PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(keke_storage PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
