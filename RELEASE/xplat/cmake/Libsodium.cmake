# Libsodium.cmake: libsodium (ISC licence, https://libsodium.org) built from its pinned, signature-checked release
# source as a static library, the same way on Linux and Windows (llvm-mingw cross or native). No system libsodium, no
# pkg-config, no autotools, no host paths: the caller names the unpacked source folder.
#     set(LIBSODIUM_SOURCE_DIR ".../libsodium-1.0.22")   # the setup tool fetches it (c3w, sha256-pinned)
#     include(".../xplat/cmake/Libsodium.cmake")          # defines the target sodium_static (alias xplat::sodium)
# Only libsodium's portable C is built (the .S files and the CPU-specific SIMD paths stay out, since their HAVE_*
# switches are left undefined), so one set of objects runs on any x86-64 PC. The multiplayer layer encrypts a few KB/s,
# so the speed of the reference code is plenty.
# [waw-decomp/bro1-native1] 2026-12-14 (owner: "just make sure it's portable"). Project file, MIT.

set(LIBSODIUM_VERSION "1.0.22")
set(LIBSODIUM_SHA256 "adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349")

if(NOT TARGET sodium_static)
    if(NOT LIBSODIUM_SOURCE_DIR OR NOT EXISTS "${LIBSODIUM_SOURCE_DIR}/src/libsodium/include/sodium.h")
        message(FATAL_ERROR "libsodium ${LIBSODIUM_VERSION}: set LIBSODIUM_SOURCE_DIR to its unpacked release folder")
    endif()
    set(_sodium "${LIBSODIUM_SOURCE_DIR}/src/libsodium")
    file(GLOB_RECURSE _sodium_sources CONFIGURE_DEPENDS "${_sodium}/*.c")

    # version.h from its template, with the numbers libsodium's configure.ac gives this release
    set(VERSION "${LIBSODIUM_VERSION}")
    set(SODIUM_LIBRARY_VERSION_MAJOR 26)
    set(SODIUM_LIBRARY_VERSION_MINOR 4)
    set(SODIUM_LIBRARY_MINIMAL_DEF "")
    set(_sodium_gen "${CMAKE_CURRENT_BINARY_DIR}/libsodium-${LIBSODIUM_VERSION}/include")
    configure_file("${_sodium}/include/sodium/version.h.in" "${_sodium_gen}/sodium/version.h" @ONLY)
    # version.h includes "export.h" from its own folder
    configure_file("${_sodium}/include/sodium/export.h" "${_sodium_gen}/sodium/export.h" COPYONLY)

    add_library(sodium_static STATIC ${_sodium_sources})
    add_library(xplat::sodium ALIAS sodium_static)
    target_include_directories(sodium_static
        PUBLIC "${_sodium_gen}" "${_sodium}/include"
        PRIVATE "${_sodium_gen}/sodium" "${_sodium}/include/sodium")
    # CONFIGURED: no config.h; the switches below are the whole configuration (both targets are little-endian x86-64)
    target_compile_definitions(sodium_static
        PUBLIC SODIUM_STATIC=1
        PRIVATE CONFIGURED=1 NATIVE_LITTLE_ENDIAN=1 HAVE_STDINT_H=1 HAVE_INTTYPES_H=1)
    set_target_properties(sodium_static PROPERTIES C_STANDARD 99 POSITION_INDEPENDENT_CODE ON)
    if(WIN32)
        target_link_libraries(sodium_static PUBLIC advapi32)   # RtlGenRandom: the system's random numbers
    else()
        target_compile_definitions(sodium_static PRIVATE _GNU_SOURCE=1)
    endif()
    if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
        target_compile_options(sodium_static PRIVATE -w)   # third-party code: its warnings aren't ours to fix
    endif()
endif()
