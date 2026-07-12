find_package(Maya REQUIRED)

add_library(BFXMaya SHARED
    src/AssetSelection.cpp
    src/BfxAssetInfoCmd.cpp
    src/BfxAssetNode.cpp
    src/BfxClickContext.cpp
    src/BfxFractureCmd.cpp
    src/BfxFractureSetNode.cpp
    src/BfxInfoCmd.cpp
    src/BfxPrepareCmd.cpp
    src/BfxPreviewPatternCmd.cpp
    src/BfxPreviewProxiesCmd.cpp
    src/PluginMain.cpp
)

target_compile_features(BFXMaya PRIVATE cxx_std_17)

target_link_libraries(BFXMaya PRIVATE
    BFX::Core
    Maya::Maya
)

target_include_directories(BFXMaya PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

MAYA_PLUGIN(BFXMaya)

set(BFX_MODULE_VERSION "0.6.0")
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/BFXPlugin.mod.in
    ${CMAKE_CURRENT_BINARY_DIR}/BFXPlugin.mod
    @ONLY
)

install(
    TARGETS BFXMaya
    ${MAYA_TARGET_TYPE}
    DESTINATION plug-ins/${MAYA_VERSION}/${BFX_MODULE_VERSION}
)
install(
    FILES
        ${CMAKE_SOURCE_DIR}/scripts/bfx_benchmark.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_bullet_smoke.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_artist_workflow_smoke.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_interactive.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_ui.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_demo_scene.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_impact_envelope_smoke.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_solid_smoke.py
        ${CMAKE_SOURCE_DIR}/scripts/bfx_ui_smoke.py
    DESTINATION scripts
)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/BFXPlugin.mod DESTINATION .)

if(BFX_BUILD_TESTS)
    find_program(BFX_MAYAPY_EXECUTABLE
        NAMES mayapy mayapy.exe
        PATHS "${MAYA_LOCATION}/bin"
        NO_DEFAULT_PATH
    )
    if(BFX_MAYAPY_EXECUTABLE)
        add_test(
            NAME bfx_maya_smoke
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_solid_smoke.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(bfx_maya_smoke PROPERTIES LABELS "maya")

        add_test(
            NAME bfx_maya_bullet_smoke
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_bullet_smoke.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(bfx_maya_bullet_smoke PROPERTIES LABELS "maya;bullet;physics")

        add_test(
            NAME bfx_maya_impact_envelope
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_impact_envelope_smoke.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(
            bfx_maya_impact_envelope
            PROPERTIES LABELS "maya;fracture;geometry;torus"
        )

        add_test(
            NAME bfx_maya_ui_smoke
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_ui_smoke.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(
            bfx_maya_ui_smoke
            PROPERTIES
                LABELS "maya;ui"
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        )

        add_test(
            NAME bfx_maya_artist_workflow
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_artist_workflow_smoke.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(
            bfx_maya_artist_workflow
            PROPERTIES LABELS "maya;ui;interactive"
        )

        add_test(
            NAME bfx_maya_demo
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_demo_scene.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
        )
        set_tests_properties(bfx_maya_demo PROPERTIES LABELS "maya;demo")

        add_test(
            NAME bfx_maya_benchmark
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_benchmark.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
                --iterations 12
        )
        set_tests_properties(bfx_maya_benchmark PROPERTIES LABELS "maya;benchmark")

        add_test(
            NAME bfx_maya_visual_benchmark
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_benchmark.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
                --iterations 6
                --source-patch-visuals
                --max-average-wall-ms 150
        )
        set_tests_properties(bfx_maya_visual_benchmark PROPERTIES LABELS "maya;benchmark")

        add_test(
            NAME bfx_maya_interactive_benchmark
            COMMAND "${BFX_MAYAPY_EXECUTABLE}"
                "${CMAKE_SOURCE_DIR}/scripts/bfx_benchmark.py"
                --plugin "$<TARGET_FILE:BFXMaya>"
                --iterations 4
                --source-patch-visuals
                --rigid-bodies
                --display-materials
                --physics-scene
                --impulse-strength 4.0
                --max-average-wall-ms 350
        )
        set_tests_properties(bfx_maya_interactive_benchmark PROPERTIES LABELS "maya;benchmark;interactive")
    else()
        message(WARNING "BFX Maya tests disabled: mayapy was not found under ${MAYA_LOCATION}/bin")
    endif()
endif()
