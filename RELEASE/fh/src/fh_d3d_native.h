/* [fh-native] 2026-12-01: native answers for D3D stand-ins the game calls that had none (fh_d3d_native.c). */
#pragma once
#include <stdint.h>

/* 0x00222360 D3DDevice_SetRenderState_Simple(ecx = the NV2A method, edx = the value) */
uint32_t fh_d3d_set_render_state_simple(uint32_t method, uint32_t value);
/* 0x00220A60 SetScreenSpaceOffset(float x, float y); 0x0021F370 GetScreenSpaceOffset(float *x, float *y) */
uint32_t fh_d3d_set_screen_space_offset(uint32_t x_bits, uint32_t y_bits);
uint32_t fh_d3d_get_screen_space_offset(uint32_t out_x, uint32_t out_y);

/* [fh-native] 2026-12-01 the getters RenderWare's state block reads (fh_d3d_native.c) */
uint32_t fh_d3d_get_creation_parameters(uint32_t out);                      /* 0x0021EF80 */
uint32_t fh_d3d_get_viewport(uint32_t out);                                 /* 0x0021F170 */
uint32_t fh_d3d_get_scissors(uint32_t out_count, uint32_t out_exclusive, uint32_t out_rects);  /* 0x0021F260 */
uint32_t fh_d3d_get_texture(uint32_t stage);                                /* 0x002201F0 */
uint32_t fh_d3d_get_vertex_shader(uint32_t out);                            /* 0x00221430 */
uint32_t fh_d3d_get_vertex_shader_constant(uint32_t reg, uint32_t out, uint32_t count);   /* 0x002216D0 */
uint32_t fh_d3d_get_display_field_status(uint32_t out);                     /* 0x00220490 */
uint32_t fh_d3d_resource_get_type(uint32_t resource);                       /* 0x00223C40 */
uint32_t fh_d3d_get_display_mode(uint32_t out);                             /* 0x0021F490 */
/* render to texture: a texture's level (and a cube's face) as a D3DSurface; the layout is in fh_d3d_native.c */
uint32_t fh_d3d_get_surface_level(uint32_t texture, uint32_t level);                    /* 0x00223FA0 */
uint32_t fh_d3d_get_cube_map_surface(uint32_t cube, uint32_t face, uint32_t level);     /* 0x00224020 */
/* [fh-native] 2026-12-01 the push buffer the game writes itself (fh_d3d_native.c) */
uint32_t fh_d3d_push_space(uint32_t words);                                 /* 0x002252D0 */
uint32_t fh_d3d_begin_push(uint32_t count, uint32_t return_address);        /* 0x00224E00 */
uint32_t fh_d3d_end_push(uint32_t next_word);                               /* 0x00224E20 */
uint32_t fh_d3d_resource_register(uint32_t resource, uint32_t base);        /* 0x00223CD0 */
