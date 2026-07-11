add_library(bfx_core STATIC
    src/AssetCache.cpp
    src/AssetBuilder.cpp
    src/ConvexClipper.cpp
    src/FractureSolver.cpp
    src/Geometry.cpp
    src/PatternFactory.cpp
    src/SourceMeshSnapshot.cpp
    src/SolidFracture.cpp
    src/VisualSolid.cpp
)

if(BFX_ENABLE_MANIFOLD)
  target_compile_definitions(bfx_core PUBLIC BFX_HAS_MANIFOLD=1)
  target_link_libraries(bfx_core PRIVATE manifold::manifold)
else()
  target_compile_definitions(bfx_core PUBLIC BFX_HAS_MANIFOLD=0)
endif()

add_library(BFX::Core ALIAS bfx_core)

target_compile_features(bfx_core PUBLIC cxx_std_17)

target_include_directories(bfx_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
