/* Part of ngl_vk.h: the sea as World at War draws it (Makin and the Pacific's other levels). Include ngl_vk.h, not this
 * file. */
/* The water is drawn after everything opaque and before everything blended. It shows the opaque scene behind it, tinted
 * and moved by its ripples, mirrors the sky's color, that scene and the sun or moon, and carries foam. It comes in two
 * kinds that go together:
 *   - a sheet (NGL_VK_SEA_SHEET): the far sea, a flat mesh of the level, made once with ngl_vk_mesh from corners laid
 *     out as struct ngl_vk_sea_sheet_corner. It leaves the place around the eye free where the tiles lie;
 *   - tiles (NGL_VK_SEA_TILE): the moving sea near the eye, whose corners the game works out itself and hands over for
 *     this frame: two steps of its own clock, blended here by the share the game says.
 * Nothing here moves by itself: what moves the water is the game's clock (seconds, step_share) and its corners. Each
 * draw belongs to one view (split screen: any number of views, each with its own draws).
 * A game that never calls ngl_vk_set_sea_water pays nothing for it. NGL_VK_SEA_WATER: all of this is here. */
#define NGL_VK_SEA_WATER 1
#define NGL_VK_SEA_SHEET 0u
#define NGL_VK_SEA_TILE 1u

/* A corner of a sheet's mesh, as ngl_vk_mesh takes it (NGL_VK_CORNER_FLOATS floats). */
struct ngl_vk_sea_sheet_corner {
    float place[3];
    float tangent[3];       /* where ngl_vk_mesh's other meshes keep their texture coordinates */
    float unused;
    uint32_t color;         /* a D3DCOLOR: the water's tint, its alpha how little of the scene shows through */
    float normal[3];
};

/* A corner of a tile, both steps of it. */
struct ngl_vk_sea_tile_corner {
    uint8_t older_place[4], older_slopes[4];    /* as the game packs them, x first (sea_tile.vert) */
    uint8_t color[4];                           /* red, green, blue, alpha */
    uint8_t cell[4];
    uint8_t newer_place[4], newer_slopes[4];
};

struct ngl_vk_sea_water_draw {
    uint32_t kind;                              /* NGL_VK_SEA_SHEET or NGL_VK_SEA_TILE */
    uint32_t mesh;                              /* a sheet's */
    uint32_t first_corner;                      /* a tile's, in the frame's tile_corners and tile_indices */
    uint32_t first_index, index_count;

    /* The view: Direct3D's matrices, row by row, for a world whose middle is the eye, and the view's part of the
     * picture (its left and top edge, width and height, as shares of the picture; one view: 0, 0, 1, 1). */
    float world[16], view_projection[16];
    float view_left, view_top, view_width, view_height;

    float height;                               /* the water's, above the eye (below it: negative) */
    float step_share;                           /* a tile's: how far the clock is from the older step to the newer */
    float tiles_end;                            /* 1 / the distance where the sheet begins and the tiles end; a huge
                                                 * number: no tiles, the sheet begins at the eye */

    /* The material's textures and numbers, under the names World at War's shaders give them. */
    uint32_t ripple_map, foam_map;
    float shore[3];                             /* oceanShoreValues */
    float bump[2];                              /* oceanBumpValues */
    float foam[3];                              /* oceanFoamValues */
    float mirror[3];                            /* envMapParms */
    float ripple[2];                            /* waterParams */
    float drift[2];                             /* waterScroll */
    float ripple_drift[3][2];                   /* waterScroll0 to 2 */
    float sky_color[3];                         /* waterSkyColor */
    float glint[2];                             /* waterSunValues */

    /* The scene's. */
    float seconds;                              /* the game's clock */
    float sun_direction[3], sun_color[3];       /* toward the sun or the moon */
    float fog_color[3], fog[4];                 /* fogColor, fogConsts */

    uint32_t spares_cut_outs;                   /* 1: not drawn inside the frame's cut-outs (ngl_vk/cut_outs.h) */
};

/* A frame's water, drawn in this order; every array is copied. */
struct ngl_vk_sea_water_frame {
    const struct ngl_vk_sea_water_draw *draws;
    uint32_t draw_count;
    const struct ngl_vk_sea_tile_corner *tile_corners;
    uint32_t tile_corner_count;
    const uint16_t *tile_indices;               /* three a triangle, counted from the tile's first corner */
    uint32_t tile_index_count;
};

/* The water of the frames from here on, until the next call (as ngl_vk_set_meshes); NULL or no draws: none. */
void ngl_vk_set_sea_water(const struct ngl_vk_sea_water_frame *frame);

/* What became of the water handed over since this was last asked. left_out: draws that could not be drawn (a mesh or
 * texture that isn't there, corners outside the arrays, no room, or a frame without an opaque scene). cut_outs: the
 * shapes that it was kept out of. */
struct ngl_vk_sea_water_counts {
    uint64_t sheets, tiles, left_out, cut_outs;
};
void ngl_vk_take_sea_water_counts(struct ngl_vk_sea_water_counts *counts);
