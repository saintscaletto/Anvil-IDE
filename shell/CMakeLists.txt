find_package(PkgConfig REQUIRED)

# WebKitGTK duality: Ubuntu 20.04 ships webkit2gtk-4.0, 22.04 and newer ship
# webkit2gtk-4.1. The shell targets the WebKit2 C API present in both, so the
# same source tree builds two artifacts (IMP-016).
set(ANVIL_WEBKIT "4.1" CACHE STRING "WebKitGTK SDK to build against (4.0 or 4.1)")
set_property(CACHE ANVIL_WEBKIT PROPERTY STRINGS 4.0 4.1)
if(NOT ANVIL_WEBKIT MATCHES "^4\\.[01]$")
    message(FATAL_ERROR "ANVIL_WEBKIT must be 4.0 or 4.1, got '${ANVIL_WEBKIT}'")
endif()

pkg_check_modules(WEBKIT2 REQUIRED IMPORTED_TARGET webkit2gtk-${ANVIL_WEBKIT})
pkg_check_modules(FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)

add_executable(anvil src/main.cpp)
target_link_libraries(anvil PRIVATE PkgConfig::WEBKIT2 PkgConfig::FONTCONFIG ${CMAKE_DL_LIBS} anvil_hardening)
target_compile_definitions(anvil PRIVATE ANVIL_VERSION="${PROJECT_VERSION}")
target_compile_definitions(anvil PRIVATE ANVIL_WEBKIT_API="${ANVIL_WEBKIT}")

# webkit_web_view_evaluate_javascript() arrived in WebKitGTK 2.40. Ubuntu
# 20.04 ships 2.28 (jammy: 2.36) with only the older run_javascript API, so
# the shell picks the entry point at configure time instead of assuming.
if(WEBKIT2_VERSION VERSION_GREATER_EQUAL "2.40")
    target_compile_definitions(anvil PRIVATE ANVIL_WEBKIT_HAS_EVALUATE_JAVASCRIPT=1)
    message(STATUS "WebKitGTK ${WEBKIT2_VERSION}: using webkit_web_view_evaluate_javascript")
else()
    message(STATUS "WebKitGTK ${WEBKIT2_VERSION}: using webkit_web_view_run_javascript fallback")
endif()

target_compile_options(anvil PRIVATE -ffunction-sections -fdata-sections)
target_link_options(anvil PRIVATE -Wl,--gc-sections)
target_include_directories(anvil PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)

if(ANVIL_LTO)
    set_property(TARGET anvil PROPERTY INTERPROCEDURAL_OPTIMIZATION_RELEASE TRUE)
endif()
