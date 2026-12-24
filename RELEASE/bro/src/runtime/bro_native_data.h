/* bro_native_data.h: the game's plain variables, held by the program itself instead of the emulated memory.
 *
 * tools/bro_decomp/native_data.py turns MEM32(0x0090259C) in the campaign's recompiled C into BRO_DATA32(0x0090259C) for
 * the addresses in native_data.tsv: variables the code only ever uses directly, never through a pointer, an index or a
 * block copy. They sit at the same distances from each other as in the game's .data section, so an address still finds
 * its variable in a debugger. [bro1-native1] 2026-12-15 */
#pragma once
#include <stdint.h>

#define BRO_DATA_FIRST 0x00897240u
#define BRO_DATA_BYTES 0x000F8940u

extern uint8_t bro_native_data[BRO_DATA_BYTES];

/* Once, after the program file is in the emulated memory and before any game code: the starting values. */
void bro_native_data_start(void);
/* Test runs with BRO_NATIVE_DATA_CHECK only: once a frame, reports old places something still writes. */
void bro_native_data_check(double seconds);

#define BRO_DATA_AT(type, address) (*(volatile type *)(bro_native_data + ((address) - BRO_DATA_FIRST)))
#define BRO_DATA8(address)   BRO_DATA_AT(uint8_t, address)
#define BRO_SDATA8(address)  BRO_DATA_AT(int8_t, address)
#define BRO_DATA16(address)  BRO_DATA_AT(uint16_t, address)
#define BRO_SDATA16(address) BRO_DATA_AT(int16_t, address)
#define BRO_DATA32(address)  BRO_DATA_AT(uint32_t, address)
#define BRO_SDATA32(address) BRO_DATA_AT(int32_t, address)
#define BRO_DATAF(address)   BRO_DATA_AT(float, address)
#define BRO_DATAD(address)   BRO_DATA_AT(double, address)
