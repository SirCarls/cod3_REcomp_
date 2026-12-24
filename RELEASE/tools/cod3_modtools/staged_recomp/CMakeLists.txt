cmake_minimum_required(VERSION 3.24)
project(cod3_staged_mod_runtime LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(cod3_mod_runtime STATIC
    mod_manifest.cpp
    mod_loader.cpp
    mod_script_vm.cpp
    f2_mods_tab.cpp
    forge_session.cpp
)

add_executable(test_mod_runtime
    test_mod_runtime.cpp
)

target_link_libraries(test_mod_runtime PRIVATE cod3_mod_runtime)

if(MSVC)
    target_compile_options(cod3_mod_runtime PRIVATE /W4)
    target_compile_options(test_mod_runtime PRIVATE /W4)
else()
    target_compile_options(cod3_mod_runtime PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(test_mod_runtime PRIVATE -Wall -Wextra -Wpedantic)
endif()
