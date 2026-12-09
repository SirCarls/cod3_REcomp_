/* [fh-native] 2026-12-01: Finest Hour's DirectSound, answered natively (fh_sound.c): the game's sound is mixed on the
 * PC behind the same calls (fh/config/stand_in_functions.tsv rows name these). Replaces fh_sound_timing.c. */
#pragma once
#include <stdint.h>

uint32_t fh_sound_open(void);                                                           /* 0x0023675E */
uint32_t fh_sound_create_buffer(uint32_t dsound, uint32_t desc, uint32_t out_buffer);  /* 0x00236454 */
uint32_t fh_sound_set_buffer_data(uint32_t buffer, uint32_t data, uint32_t bytes);     /* 0x00235A65 */
uint32_t fh_sound_set_format(uint32_t buffer, uint32_t format);                        /* 0x00235A49 */
uint32_t fh_sound_set_play_region(uint32_t buffer, uint32_t start, uint32_t length);   /* 0x00235457 */
uint32_t fh_sound_set_loop_region(uint32_t buffer, uint32_t start, uint32_t length);   /* 0x00234A15 */
uint32_t fh_sound_set_position(uint32_t buffer, uint32_t position);                    /* 0x00234A71 */
uint32_t fh_sound_get_position(uint32_t buffer, uint32_t out_play, uint32_t out_write);/* 0x00234A51 */
uint32_t fh_sound_play(uint32_t buffer, uint32_t flags);                               /* 0x002349B5 */
uint32_t fh_sound_stop(uint32_t buffer);                                               /* 0x002349D9 */
uint32_t fh_sound_stop_ex(uint32_t buffer, uint32_t flags);                            /* 0x002349F1 */
uint32_t fh_sound_get_status(uint32_t buffer, uint32_t out_status);                    /* 0x00234A35 */
uint32_t fh_sound_release(uint32_t buffer);                                            /* 0x00233585 */
uint32_t fh_sound_set_volume(uint32_t buffer, uint32_t volume);                        /* 0x00234961 */
uint32_t fh_sound_set_headroom(uint32_t buffer, uint32_t headroom);                    /* 0x0023497D */
uint32_t fh_sound_set_frequency(uint32_t buffer, uint32_t hz);                         /* 0x0023539F */
uint32_t fh_sound_set_mix_bins(uint32_t buffer, uint32_t mix_bins);                    /* 0x002353D7 */
uint32_t fh_sound_set_mix_bin_volumes(uint32_t buffer, uint32_t mix_bins);             /* 0x00234999 */
uint32_t fh_sound_set_output_buffer(uint32_t buffer, uint32_t output);                 /* 0x002353BB */
uint32_t fh_sound_set_all_parameters(uint32_t buffer, uint32_t params, uint32_t apply);/* 0x002353F3 */
uint32_t fh_sound_set_rolloff_curve(uint32_t buffer, uint32_t points, uint32_t count, uint32_t apply); /* 0x00235413 */
uint32_t fh_sound_set_i3dl2_source(uint32_t buffer, uint32_t params, uint32_t apply);  /* 0x00235437 */
/* the listener: which 0 distance factor, 1 rolloff factor, 2 Doppler factor; a float's bits */
uint32_t fh_sound_listener_factor(int which, uint32_t value, uint32_t apply);   /* 0x00236478, 0x0023653F, 0x0023649C */
/* which 0 position, 1 velocity */
/* 0x0023650A, 0x00236563 */
uint32_t fh_sound_listener_vector(int which, uint32_t x, uint32_t y, uint32_t z, uint32_t apply);
uint32_t fh_sound_listener_orientation(uint32_t args);  /* 0x002364C0: the guest address of its 7 arguments */
uint32_t fh_sound_set_i3dl2_listener(uint32_t params, uint32_t apply);                  /* 0x00236598 */
uint32_t fh_sound_commit(void);                                                         /* 0x00235F5C */
