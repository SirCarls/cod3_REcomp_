# The camo classes' source files, listed once: the campaign game, the multiplayer game and the tests all include
# this file and add COD3_CAMO_SOURCES to their own list.
set(COD3_CAMO_SOURCES
    ${CMAKE_CURRENT_LIST_DIR}/block_decoder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/block_encoder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_choices.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_file.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_folder.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_index.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_loader.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_motion.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_reading_thread.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_store.cpp
    ${CMAKE_CURRENT_LIST_DIR}/camo_system.cpp
    ${CMAKE_CURRENT_LIST_DIR}/checksum.cpp
    ${CMAKE_CURRENT_LIST_DIR}/gun_choices.cpp
    ${CMAKE_CURRENT_LIST_DIR}/picture_preparer.cpp
    ${CMAKE_CURRENT_LIST_DIR}/seen_guns.cpp
    ${CMAKE_CURRENT_LIST_DIR}/wear_log.cpp
)
