# The glove classes' source files, listed once: the campaign game, the multiplayer game and the tests all include this
# file and add COD3_GLOVES_SOURCES to their own list. They use the camo classes (../camo/sources.cmake), too.
set(COD3_GLOVES_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/arms_choices.cpp
    ${CMAKE_CURRENT_LIST_DIR}/arms_file.cpp
    ${CMAKE_CURRENT_LIST_DIR}/arms_mover.cpp
    ${CMAKE_CURRENT_LIST_DIR}/arms_reader.cpp
    ${CMAKE_CURRENT_LIST_DIR}/arms_rig.cpp
    ${CMAKE_CURRENT_LIST_DIR}/arms_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/fitted_arms.cpp
    ${CMAKE_CURRENT_LIST_DIR}/front_side.cpp
    ${CMAKE_CURRENT_LIST_DIR}/game_arm_finder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/game_skeleton.cpp
    ${CMAKE_CURRENT_LIST_DIR}/gloves_system.cpp
    ${CMAKE_CURRENT_LIST_DIR}/hand_fit.cpp
    ${CMAKE_CURRENT_LIST_DIR}/joint_pairing.cpp
    ${CMAKE_CURRENT_LIST_DIR}/turn.cpp
    ${CMAKE_CURRENT_LIST_DIR}/worn_arm.cpp
)
# Nothing fused in the fit of worn arms: a multiply and an add round one after the other on every PC and compiler.
set_source_files_properties(${COD3_GLOVES_SOURCES} PROPERTIES
    COMPILE_OPTIONS "$<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-ffp-contract=off>")
