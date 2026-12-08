# CMake 3.16 (Ubuntu 20.04) only knows the legacy GTest::GTest / GTest::Main
# imported names; GTest::gtest_main appears in CMake 3.20. Resolve whichever
# the running CMake provides so one tree configures everywhere.
find_package(GTest REQUIRED)
include(GoogleTest)
if(TARGET GTest::gtest_main)
    set(ANVIL_GTEST_MAIN GTest::gtest_main)
else()
    set(ANVIL_GTEST_MAIN GTest::Main)
endif()

add_executable(anvil_fake_lsp fake_lsp_server.cpp)
target_link_libraries(anvil_fake_lsp PRIVATE anvil_core_lib)

add_executable(anvil_core_tests
    test_environment.cpp
    test_fs_util.cpp
    test_git.cpp
    test_jsonrpc.cpp
    test_line_reader.cpp
    test_lsp_client.cpp
    test_lsp_transport.cpp
    test_process.cpp
    test_recent.cpp
    test_redact.cpp
    test_sandbox.cpp
    test_settings.cpp
    test_seccomp.cpp
    test_server.cpp
    test_strings.cpp
    test_symbol_index.cpp
    test_validate.cpp
    test_workspace.cpp
    test_workspace_edit.cpp
    test_watcher.cpp
)
target_link_libraries(anvil_core_tests PRIVATE anvil_core_lib ${ANVIL_GTEST_MAIN})
target_compile_definitions(anvil_core_tests PRIVATE
    ANVIL_FAKE_LSP_PATH="$<TARGET_FILE:anvil_fake_lsp>"
    ANVIL_CORE_PATH="$<TARGET_FILE:anvil-core>"
)
add_dependencies(anvil_core_tests anvil_fake_lsp anvil-core)
# A hanging test must fail quickly, not consume the CI job's six-hour limit.
# `Watcher.ReportsCreatedFile` did exactly that once (BUG-021): the test
# deadlocked and the matrix job sat there until GitHub cancelled it. Every test
# gets a hard timeout, and the label is used by test.sh to report which one.
set(ANVIL_TEST_TIMEOUT 120 CACHE STRING
    "Hard per-test timeout in seconds; a hang fails the build, it does not wait")
gtest_discover_tests(anvil_core_tests
    DISCOVERY_TIMEOUT 30
    PROPERTIES TIMEOUT ${ANVIL_TEST_TIMEOUT})
