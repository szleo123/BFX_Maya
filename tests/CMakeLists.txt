add_executable(bfx_core_tests
    test_core.cpp
)

target_link_libraries(bfx_core_tests PRIVATE BFX::Core)

add_test(NAME bfx_core_tests COMMAND bfx_core_tests)

