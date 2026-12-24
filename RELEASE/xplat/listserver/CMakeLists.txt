# xplat/listserver: MPLS, the shared multiplayer list server protocol (include/mpls/mpls.h, PROTOCOL.md).
#   libmpls       the library every game links (no sockets; sans I/O)  -> target mpls (alias xplat::mpls)
#   mpls_xnet     MPLS on the shared UDP layer's hooks (needs xnet_udp's socket code; here compiled as objects only
#                 until that lands in the BRO lane)
#   mpls-server   the list server + relay anyone can run (Linux and Windows)
#   mpls-probe    a command-line client for tests
#   mpls_test     unit and scenario tests; mpls_fuzz_run the standalone fuzz driver (both run under Wine too)
#   mpls_fuzz     the libFuzzer build (clang only, -DMPLS_LIBFUZZER=ON)
# Configure with -DLIBSODIUM_SOURCE_DIR=<the unpacked, pinned libsodium-1.0.22> (xplat/cmake/Libsodium.cmake).
# -DMPLS_SANITIZE=ON adds AddressSanitizer + UndefinedBehaviorSanitizer to everything (Linux).
# [mp-listserver] 2026-12-14. Project code, MIT.
cmake_minimum_required(VERSION 3.20)
project(mpls C)

option(MPLS_SANITIZE "ASan + UBSan" OFF)
option(MPLS_LIBFUZZER "Build the libFuzzer harness (clang)" OFF)
option(MPLS_TESTS "Build the tests and tools" ON)

include("${CMAKE_CURRENT_LIST_DIR}/../cmake/Libsodium.cmake")

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    set(MPLS_WARN -Wall -Wextra -Wshadow -Wformat=2 -Wformat-security -Wvla -Wno-unused-parameter)
endif()
if(MPLS_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
    add_link_options(-fsanitize=address,undefined)
endif()
if(WIN32 AND CMAKE_C_COMPILER_ID MATCHES "Clang|GNU")
    add_link_options(-static)   # one .exe, no runtime DLLs to carry (and nothing for Wine to look for)
endif()

set(MPLS_SOURCES src/mpls_wire.c src/mpls_node.c)

add_library(mpls STATIC ${MPLS_SOURCES})
add_library(xplat::mpls ALIAS mpls)
target_include_directories(mpls PUBLIC "${CMAKE_CURRENT_LIST_DIR}/include")
target_link_libraries(mpls PUBLIC sodium_static)
target_compile_options(mpls PRIVATE ${MPLS_WARN})
set_target_properties(mpls PROPERTIES POSITION_INDEPENDENT_CODE ON)

# MPLS on the shared UDP layer: objects only here (the layer's socket code, xnet_udp.c, is the BRO lane's)
add_library(mpls_xnet_obj OBJECT src/mpls_xnet_udp.c src/mpls_xnet_group.c)   # adapter + the BRO group bridge
target_include_directories(mpls_xnet_obj PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include" "${CMAKE_CURRENT_LIST_DIR}/../include")
target_link_libraries(mpls_xnet_obj PRIVATE sodium_static)
target_compile_options(mpls_xnet_obj PRIVATE ${MPLS_WARN})

if(MPLS_TESTS)
    set(MPLS_NET_LIBS "")
    if(WIN32)
        set(MPLS_NET_LIBS ws2_32)
    endif()
    add_executable(mpls-server server/mpls_server.c server/mpls_sock.c)
    add_executable(mpls-probe server/mpls_probe.c server/mpls_sock.c)
    foreach(t mpls-server mpls-probe)
        target_include_directories(${t} PRIVATE server)
        target_link_libraries(${t} PRIVATE mpls ${MPLS_NET_LIBS})
        target_compile_options(${t} PRIVATE ${MPLS_WARN})
    endforeach()

    add_executable(mpls_test tests/mpls_test.c)
    target_link_libraries(mpls_test PRIVATE mpls)

    # the adapter and the group bridge against a stand-in of the shared layer (no sockets: same on Linux and Wine)
    add_executable(mpls_xnet_test tests/mpls_xnet_test.c $<TARGET_OBJECTS:mpls_xnet_obj>)
    target_include_directories(mpls_xnet_test PRIVATE "${CMAKE_CURRENT_LIST_DIR}/include" "${CMAKE_CURRENT_LIST_DIR}/../include")
    target_link_libraries(mpls_xnet_test PRIVATE mpls)

    # the fuzz builds see the dispatcher hook (MPLS_FUZZING); games and the server never have it
    add_library(mpls_fuzzlib STATIC ${MPLS_SOURCES})
    target_include_directories(mpls_fuzzlib PUBLIC "${CMAKE_CURRENT_LIST_DIR}/include")
    target_link_libraries(mpls_fuzzlib PUBLIC sodium_static)
    target_compile_definitions(mpls_fuzzlib PRIVATE MPLS_FUZZING=1)
    add_executable(mpls_fuzz_run tests/mpls_fuzz.c)
    target_compile_definitions(mpls_fuzz_run PRIVATE MPLS_FUZZ_STANDALONE=1)
    target_link_libraries(mpls_fuzz_run PRIVATE mpls_fuzzlib)
    if(MPLS_LIBFUZZER)
        # the library itself carries the fuzzer's coverage marks (the harness alone would leave it blind)
        target_compile_options(mpls_fuzzlib PRIVATE -fsanitize=fuzzer-no-link)
        add_executable(mpls_fuzz tests/mpls_fuzz.c)
        target_compile_options(mpls_fuzz PRIVATE -fsanitize=fuzzer)
        target_link_options(mpls_fuzz PRIVATE -fsanitize=fuzzer)
        target_link_libraries(mpls_fuzz PRIVATE mpls_fuzzlib)
    endif()
    enable_testing()
    add_test(NAME mpls_test COMMAND mpls_test)
    add_test(NAME mpls_fuzz_run COMMAND mpls_fuzz_run --iterations 200000)
endif()
