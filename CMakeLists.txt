cmake_minimum_required(VERSION 3.18)

project(BFXPlugin LANGUAGES CXX)
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

set(CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/cmake" ${CMAKE_MODULE_PATH})

set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED True)

option(BFX_BUILD_TESTS "Build BFX core tests" ON)
option(BFX_BUILD_LEGACY_BACKEND "Build the original prototype backend and viewer" OFF)
option(BFX_BUILD_MAYA_PLUGIN "Build the remake Maya plugin target" OFF)
option(BFX_BUILD_LEGACY_MAYA_PLUGIN "Build the original Maya plugin wrapper" OFF)

add_subdirectory(core)

if(BFX_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()

if(BFX_BUILD_LEGACY_BACKEND OR BFX_BUILD_LEGACY_MAYA_PLUGIN)
  add_subdirectory(BFX)
endif()

if(BFX_BUILD_MAYA_PLUGIN)
  add_subdirectory(maya)
endif()

if(BFX_BUILD_LEGACY_MAYA_PLUGIN)
  if(NOT DEFINED MAYA_LOCATION)
    set(MAYA_LOCATION "$ENV{MAYA_LOCATION}" CACHE PATH "Autodesk Maya installation directory")
  endif()

  find_package(Maya REQUIRED)

  set(BFX_SOURCE_DIR ${CMAKE_SOURCE_DIR}/BFX/src)

  file(GLOB_RECURSE PLUGIN_SOURCE_SRCS ${CMAKE_SOURCE_DIR}/src/*.cpp)
  file(GLOB_RECURSE PLUGIN_SOURCE_HEADERS ${CMAKE_SOURCE_DIR}/src/*.h)

  set(SOURCES
      ${BFX_SOURCE_DIR}/vec.cpp
      ${PLUGIN_SOURCE_SRCS}
  )

  set(HEADERS
      ${BFX_SOURCE_DIR}/vec.h
      ${PLUGIN_SOURCE_HEADERS}
  )

  add_library(${PROJECT_NAME} SHARED ${SOURCES} ${HEADERS})

  target_link_libraries(${PROJECT_NAME} PRIVATE
      BFX
      BFX::Core
      Maya::Maya
  )
  target_include_directories(${PROJECT_NAME}
      PUBLIC ${BFX_SOURCE_DIR}
      PRIVATE Maya::Maya
      PUBLIC "${CMAKE_CURRENT_BINARY_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}"
  )
  MAYA_PLUGIN(${PROJECT_NAME})

  install(TARGETS ${PROJECT_NAME} ${MAYA_TARGET_TYPE} DESTINATION plug-ins/${MAYA_VERSION})
endif()
