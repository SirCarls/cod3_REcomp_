# [acct2-bro] 2026-11-29 xplat/subhost: the sub-process system's host program (subhost.c; owner 04:05 "a sub-process
# system so we don't have to re-load the windows on level change", 04:07 "every title"). One small program with SDL3
# (the static SDL3 every title's SDK or build already has); the game's side is the header subhost_child.h, nothing to
# build. Used on its own (cmake -S xplat/subhost, with SDL3 found through CMAKE_PREFIX_PATH) or from a title's build
# (add_subdirectory(<xplat>/subhost subhost), where SDL3's targets already exist).
cmake_minimum_required(VERSION 3.20)
project(subhost C)
if(NOT TARGET SDL3::SDL3-static AND NOT TARGET SDL3::SDL3)
    find_package(SDL3 CONFIG REQUIRED)
endif()
add_executable(subhost WIN32 subhost.c)
if(TARGET SDL3::SDL3-static)
    target_link_libraries(subhost PRIVATE SDL3::SDL3-static)
else()
    target_link_libraries(subhost PRIVATE SDL3::SDL3)
endif()
if(NOT WIN32)
    target_link_libraries(subhost PRIVATE ${CMAKE_DL_LIBS})
endif()
