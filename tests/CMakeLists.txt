add_executable(bfx_core_tests
    test_core.cpp
)

target_link_libraries(bfx_core_tests PRIVATE BFX::Core)

if(MSVC)
    target_compile_options(bfx_core_tests PRIVATE /UNDEBUG)
else()
    target_compile_options(bfx_core_tests PRIVATE -UNDEBUG)
endif()

add_test(NAME bfx_core_tests COMMAND bfx_core_tests)
