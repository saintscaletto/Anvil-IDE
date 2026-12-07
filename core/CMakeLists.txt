# The version floors below are the oldest those packages ship in the
# supported matrix: Ubuntu 20.04 has nlohmann_json 3.7.3, spdlog 1.5.0 and
# GTest 1.10. The API used by this tree (json::contains/value/at, rotating and
# stderr sinks, spdlog::flush_every) exists in all of them.
find_package(nlohmann_json 3.7 REQUIRED)
find_package(spdlog 1.5 REQUIRED)
find_package(Threads REQUIRED)
find_package(PkgConfig REQUIRED)

# The Debian packages are the supported path and link the distro's shared
# spdlog. The tar.gz fallback has to run on distributions whose soname is
# different (Debian 12 ships libspdlog.so.1.10, not .so.1), so it is built
# header-only: the same API, compiled into the binary, no runtime dependency.
option(ANVIL_SPDLOG_HEADER_ONLY "Compile spdlog into the binaries" OFF)

# The portable build runs on glibc older than the build userland's. libstdc++
# then references pthread_cond_clockwait (glibc 2.30), which Astra 2.12 does not
# export, so the shim supplies it. Normal packages keep the system symbol.
option(ANVIL_PORTABLE_COMPAT "Provide symbols newer than the oldest target glibc" OFF)

add_library(anvil_core_lib STATIC
    src/environment.cpp
    src/git.cpp
    src/git_branch.cpp
    src/recent.cpp
    src/settings.cpp
    src/ipc/cancel.cpp
    src/ipc/jsonrpc.cpp
    src/ipc/server.cpp
    src/ipc/validate.cpp
    src/lsp/client.cpp
    src/lsp/manager.cpp
    src/lsp/transport.cpp
    src/lsp/uri.cpp
    src/lsp/workspace_edit.cpp
    src/security/sandbox.cpp
    src/security/seccomp.cpp
    src/security/secrets.cpp
    src/util/fs_util.cpp
    src/util/log.cpp
    src/util/process.cpp
    src/util/strings.cpp
    src/util/thread_pool.cpp
    src/workspace/symbol_index.cpp
    src/workspace/watcher.cpp
    src/workspace/workspace.cpp
)
if(ANVIL_PORTABLE_COMPAT)
    target_sources(anvil_core_lib PRIVATE src/util/glibc_compat.c)
endif()

target_include_directories(anvil_core_lib PUBLIC include)
if(ANVIL_SPDLOG_HEADER_ONLY)
    # Only the headers are taken from the package: linking -lspdlog here would
    # put the soname back into the binary, which is exactly what this build
    # exists to avoid. spdlog's .pc file exists on every supported release,
    # unlike its CMake target names, which changed between 1.5 and 1.15.
    pkg_check_modules(SPDLOG_HDR REQUIRED spdlog)
    target_include_directories(anvil_core_lib SYSTEM PUBLIC ${SPDLOG_HDR_INCLUDE_DIRS})
    target_link_libraries(anvil_core_lib PUBLIC
        nlohmann_json::nlohmann_json
        Threads::Threads
    )
    target_compile_definitions(anvil_core_lib PUBLIC SPDLOG_HEADER_ONLY=1)
    # Distributions that build spdlog against an external fmt (Ubuntu 22.04+)
    # define SPDLOG_FMT_EXTERNAL in the .pc file. With header-only spdlog the
    # fmt symbols are then unresolved at link time unless libfmt is linked too;
    # 20.04's spdlog 1.5 bundles fmt and does not set the flag, so this is only
    # added where the package actually asks for it.
    if(SPDLOG_HDR_CFLAGS MATCHES "SPDLOG_FMT_EXTERNAL")
        pkg_check_modules(FMT_HDR REQUIRED fmt)
        target_include_directories(anvil_core_lib SYSTEM PUBLIC ${FMT_HDR_INCLUDE_DIRS})
        target_link_libraries(anvil_core_lib PUBLIC ${FMT_HDR_LIBRARIES})
        target_link_directories(anvil_core_lib PUBLIC ${FMT_HDR_LIBRARY_DIRS})
        target_compile_definitions(anvil_core_lib PUBLIC SPDLOG_FMT_EXTERNAL=1)
    endif()
else()
    target_link_libraries(anvil_core_lib PUBLIC
        nlohmann_json::nlohmann_json
        spdlog::spdlog
        Threads::Threads
    )
endif()
# libsecret is loaded with dlopen at runtime, so the packages work on systems
# without a keyring; the link is only against the dynamic loader itself.
target_link_libraries(anvil_core_lib PUBLIC ${CMAKE_DL_LIBS})
target_compile_features(anvil_core_lib PUBLIC cxx_std_20)
target_link_libraries(anvil_core_lib PUBLIC anvil_hardening)

if(ANVIL_LTO)
    set_property(TARGET anvil_core_lib PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()

add_executable(anvil-core src/main.cpp)
target_link_libraries(anvil-core PRIVATE anvil_core_lib)
target_link_options(anvil-core PRIVATE -Wl,--gc-sections)
target_compile_options(anvil-core PRIVATE -ffunction-sections -fdata-sections)
if(ANVIL_LTO)
    set_property(TARGET anvil-core PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()

# Git invokes this binary itself (credential.helper=<absolute path>), so it
# speaks the credential protocol on stdin/stdout and is the only process that
# touches the keyring. It is installed next to anvil-core.
add_executable(anvil-git-credential src/git_credential.cpp)
target_link_libraries(anvil-git-credential PRIVATE anvil_core_lib)
target_link_options(anvil-git-credential PRIVATE -Wl,--gc-sections)
target_compile_options(anvil-git-credential PRIVATE -ffunction-sections -fdata-sections)
if(ANVIL_LTO)
    set_property(TARGET anvil-git-credential PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()
