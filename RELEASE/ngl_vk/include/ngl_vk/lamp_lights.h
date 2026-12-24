/* Part of ngl_vk.h: lamps, lights with a place, a reach and a shadow map of their own. Include ngl_vk.h, not this file.
 *
 * A lamp lights a surface by
 *
 *     color x max(N . L, 0) x the falloff curve at (distance x inverse_radius) x how much of it reaches the surface
 *
 * and that light is added to the draw's other light (the lightmap's, or a model's own). How much of it reaches the
 * surface comes from the lamp's cone, its shadow map and the share the game worked out beforehand (its "baked" share),
 * put together as the draw's lamp_share says (ngl_vk_mesh_draw).
 *
 * Every place is measured from the eye of the view that draws, along the world's axes, so a lamp seen by two players
 * is two ngl_vk_lamp entries. Both can name the same shadow map, which is then drawn once. */
#define NGL_VK_LAMPS 1

/* The largest shadow map a lamp can have, a side in texels. */
#define NGL_VK_LAMP_MAP_SIZE 1024u
/* The most shadow maps in one frame. */
#define NGL_VK_LAMP_MAPS 16u

/* One lamp as one view sees it. */
struct ngl_vk_lamp {
    float place[3];             /* from the eye */
    float inverse_radius;       /* 1 / the distance it reaches */
    float color[3];
    float direction[3];         /* from what it lights back to the lamp, along the middle of its cone; unit length */
    /* The cone: saturate((L . direction) x cone_scale + cone_offset) to the power cone_power, 1 in its middle and 0
     * past its edge. A lamp that shines all around has scale 0, offset 1 and power 0. shadow_strength: how far the
     * shadow map counts, 0 to 1. */
    float cone_scale, cone_offset, cone_power, shadow_strength;
    /* The falloff curve: falloff_count colors (red, green, blue) from first_falloff in the frame's list, spread evenly
     * from the lamp (0) to its radius (1) as the texels of a picture are, and blended between their middles. */
    uint32_t first_falloff, falloff_count;
    uint32_t shadow_map;        /* the frame's shadow map it reads, from 1; 0: it has none */
    /* From a place (from the eye, a row vector) to the shadow map's clip space: x and y -1 to 1 across the map (y up),
     * z 0 at the lamp to 1 at its radius. The same depth as the sun's shadow maps, whichever way the scene's runs. */
    float to_shadow_map[16];
};

/* One lamp's shadow map: the casters drawn into it. Each caster is an ngl_vk_mesh_draw whose view_projection leads into
 * the map's clip space (as to_shadow_map). Its texture and alpha tests cut holes in its shadow, and its cull (with
 * blended_cull set) says which of its sides cast. Nothing of it is drawn into the picture. */
struct ngl_vk_lamp_map {
    uint32_t size;                          /* a side in texels, 1 to NGL_VK_LAMP_MAP_SIZE */
    uint32_t first_caster, caster_count;    /* in the frame's list of casters */
};

/* A frame's lamps. */
struct ngl_vk_lamp_frame {
    const struct ngl_vk_lamp *lamps;
    uint32_t lamp_count;
    const float (*falloff)[3];
    uint32_t falloff_count;
    const struct ngl_vk_lamp_map *maps;
    uint32_t map_count;                     /* at most NGL_VK_LAMP_MAPS; a lamp naming a later one goes without */
    const struct ngl_vk_mesh_draw *casters;
    uint32_t caster_count;
    /* How far casters are moved away from the lamp, so a surface doesn't shade itself: by the depth's slope across a
     * texel, and by steps of a 24-bit depth. */
    float slope_bias, constant_bias;
};

/* The lamps of the draws the next ngl_vk_set_meshes gives (the lists are copied; that call alone uses them). A draw
 * names its lamp by its `lamp`. A game that never calls this is drawn as before and no memory is taken for lamps. */
void ngl_vk_set_lamps(const struct ngl_vk_lamp_frame *frame);

