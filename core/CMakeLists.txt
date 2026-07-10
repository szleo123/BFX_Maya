add_library(bfx_core STATIC
    src/AssetCache.cpp
    src/AssetBuilder.cpp
    src/ConvexClipper.cpp
    src/FractureSolver.cpp
    src/Geometry.cpp
    src/PatternFactory.cpp
    src/SourceMeshSnapshot.cpp
)

add_library(BFX::Core ALIAS bfx_core)

target_compile_features(bfx_core PUBLIC cxx_std_17)

target_include_directories(bfx_core
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
)
