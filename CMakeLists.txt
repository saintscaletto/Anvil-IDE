cmake_minimum_required(VERSION 3.16)

# core/include/anvil/version.hpp is the single source of truth for the
# version. CMake, the shell, the Debian metadata and the SBOM all derive from
# it; scripts/check-version.sh fails the build if a copy drifts.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/core/include/anvil/version.hpp" ANVIL_VERSION_HEADER)
string(REGEX MATCH "kVersion = \"([0-9]+\\.[0-9]+\\.[0-9]+)\"" ANVIL_VERSION_MATCH "${ANVIL_VERSION_HEADER}")
set(ANVIL_VERSION "${CMAKE_MATCH_1}")
if(NOT ANVIL_VERSION)
    message(FATAL_ERROR "cannot read kVersion from core/include/anvil/version.hpp")
endif()

project(anvil VERSION ${ANVIL_VERSION} LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
# Never bake local sysroot or build-tree paths into shipped binaries.
set(CMAKE_SKIP_BUILD_RPATH TRUE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH "")

option(ANVIL_BUILD_SHELL "Build the native WebKitGTK shell" ON)
option(ANVIL_BUILD_TESTS "Build the test suite" ON)
option(ANVIL_DEV_MODE "Allow explicit unsafe development fallbacks" OFF)
option(ANVIL_WERROR "Treat warnings as errors" ON)
option(ANVIL_LTO "Enable link-time optimisation in release builds" ON)
option(ANVIL_STATIC_LIBSTDCXX "Link libstdc++ and libgcc statically" OFF)

# _FORTIFY_SOURCE=3 needs a compiler and a libc that understand it
# (GCC 12+, glibc 2.35+). Older toolchains still get level 2, which is what
# their headers implement anyway; silently claiming level 3 would be wrong.
set(ANVIL_FORTIFY_LEVEL 2)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND
   CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 12)
    set(ANVIL_FORTIFY_LEVEL 3)
endif()

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

add_library(anvil_hardening INTERFACE)
target_compile_options(anvil_hardening INTERFACE
    -Wall -Wextra -Wpedantic -Wshadow -Wnon-virtual-dtor
    -fstack-protector-strong
    $<$<OR:$<CONFIG:Release>,$<CONFIG:RelWithDebInfo>>:-D_FORTIFY_SOURCE=${ANVIL_FORTIFY_LEVEL}>
)
if(ANVIL_WERROR)
    target_compile_options(anvil_hardening INTERFACE -Werror)
endif()
target_compile_options(anvil_hardening INTERFACE $<$<COMPILE_LANGUAGE:CXX>:-fPIE>)
target_link_options(anvil_hardening INTERFACE
    -pie
    -Wl,-z,relro
    -Wl,-z,now
    -Wl,-z,noexecstack
)

if(ANVIL_STATIC_LIBSTDCXX)
    target_link_options(anvil_hardening INTERFACE -static-libstdc++ -static-libgcc)
    # A statically linked libstdc++ must not export its symbols from the
    # executable. WebKitGTK is a C++ shared library: when the executable also
    # defines libstdc++ symbols, the loader binds WebKit's internal calls to the
    # older static copy, and the process aborts with std::bad_alloc during GTK
    # initialisation (observed on Astra 1.7 with WebKitGTK 2.36).
    if(NOT APPLE)
        target_link_options(anvil_hardening INTERFACE -Wl,--exclude-libs,ALL)
    endif()
endif()

if(ANVIL_DEV_MODE)
    add_compile_definitions(ANVIL_DEV_MODE=1)
else()
    add_compile_definitions(ANVIL_DEV_MODE=0)
endif()

add_subdirectory(core)

if(ANVIL_BUILD_SHELL)
    add_subdirectory(shell)
endif()

if(ANVIL_BUILD_TESTS)
    enable_testing()
    add_subdirectory(core/tests)
endif()
