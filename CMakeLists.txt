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
option(BFX_ENABLE_MANIFOLD "Use Manifold for persistent visual-solid geometry" ON)

if(BFX_ENABLE_MANIFOLD)
  include(FetchContent)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build static dependencies" FORCE)
  set(MANIFOLD_CROSS_SECTION OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_CBIND OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_PYBIND OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_JSBIND OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_TEST OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_PAR OFF CACHE BOOL "" FORCE)
  set(MANIFOLD_DOWNLOADS OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(
    manifold
    URL https://codeload.github.com/elalish/manifold/zip/refs/tags/v3.4.1
    URL_HASH SHA256=5c6e7b2ca7a2552f3a2ae6f50b87fd98a68bdda45fd2558f4aab6f2c84f10dd9
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  FetchContent_GetProperties(manifold)
  if(NOT manifold_POPULATED)
    if(POLICY CMP0169)
      cmake_policy(SET CMP0169 OLD)
    endif()
    FetchContent_Populate(manifold)
    # Manifold is statically embedded in BFXMaya. Keep its development headers,
    # libraries, and package metadata out of the artist-facing Maya module.
    add_subdirectory(
      ${manifold_SOURCE_DIR}
      ${manifold_BINARY_DIR}
      EXCLUDE_FROM_ALL
    )
  endif()
endif()

add_subdirectory(core)

if(BFX_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(BFX_BUILD_MAYA_PLUGIN)
  add_subdirectory(maya)
endif()
