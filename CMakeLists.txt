cmake_minimum_required(VERSION 3.18)

project(BFX_Maya LANGUAGES CXX)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

option(BFX_BUILD_TESTS "Build BFX core tests" ON)
option(BFX_BUILD_MAYA_PLUGIN "Build the remake Maya plugin target" OFF)

add_subdirectory(core)

if(BFX_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(BFX_BUILD_MAYA_PLUGIN)
  add_subdirectory(maya)
endif()
