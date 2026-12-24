/* Big Red One: the native stand-ins of the native1 lane that read the game's registers and stack themselves ("native
 * NAME" rows of bro/config/stand_in_functions.tsv), declared for the generated stand_ins.c. [waw-decomp/bro1-native1]
 * 2026-12-01. "typed" rows need nothing here: the generator writes their prototypes. */
#ifndef BRO_NATIVE_ROWS_H
#define BRO_NATIVE_ROWS_H

/* bro/src/runtime/bro_no_online.c (WS4: no USB stack, no network; BRO_NO_ONLINE=0 the game's code) */
void bro_x_init_devices(void);
void bro_xonline_startup(void);
void bro_xonline_get_users(void);
void bro_xonline_cleanup(void);
void bro_wsa_startup(void);
void bro_xnet_get_ethernet_link_status(void);

/* bro/src/settings/bro_video_mode.c (WS4: the video settings the game asks for, from the port's display settings) */
void bro_ex_query_non_volatile_setting(void);

/* bro/src/runtime/bro_file_io_immediate.c (audit item M: a read's completion runs when it's issued) */
void bro_file_device_issue_io(void);
void bro_movie_queue_reads(void);

/* bro/src/runtime/bro_turret_view.c (a mounted gun's aim, eye and barrel drawn per frame; BRO_TURRET_VIEW=1) */
void bro_turret_g_run_frame(void);
void bro_turret_update_turn_fx_and_bones(void);
void bro_turret_predict_player_state(void);

/* bro/src/runtime/bro_pm_capsule_push.c (a player standing still stays put: nothing pushed, origin unchanged) */
void bro_pm_push_capsule_out_of_solids(void);
void bro_player_touch(void);
/* bro/src/runtime/bro_push_apart.c (pushed out of a character sideways only, at any frame rate) */
void bro_push_away_from_entities(void);

/* bro/src/runtime/bro_fx_mesh.c (B1: the effects' models, FxOp31, drawn natively; on, BRO_NGL_MESHSECTION=0 off) */
uint32_t bro_fx_mesh_vs_constants(uint32_t first_register, uint32_t data, uint32_t dwords);
uint32_t bro_fx_mesh_set_texture(uint32_t stage, uint32_t nGL_texture);
uint32_t bro_fx_mesh_draw_section(uint32_t section);

#if defined(BRO_MP)
#if defined(BRO_MP)
void bro_mp_level_pump(void);    /* bro_mp_level_pump.c: the network while a level loads */
#endif
#include "bro_mp_peer.h"        /* [bro1-native1] 2026-12-15 messages from other players: type check and limit */
#include "bro_mp_messages.h"    /* [bro1-native1] 2026-12-15 multiplayer's packet readers */
#include "../debug/bro_mp_trace.h"   /* [bro1-native1] 2026-12-15 Demonware's log */
#endif

#endif
