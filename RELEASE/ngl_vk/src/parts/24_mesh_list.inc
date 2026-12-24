/* Part of ngl_vk.c (included there, in order; lines 5955-6095 of the one-file version): taking the frame's list of mesh draws from the game. */

static void slots_note(uint32_t taken, uint32_t refused)
{
    slots_refused_draws += refused;
    if (taken <= slots_peak)
        return;
    slots_peak = taken;
    if (taken / 512u > slots_peak_said / 512u || !slots_peak_said) {
        slots_peak_said = taken;
        fprintf(stderr, "[ngl_vk] [slots] a frame took %u of its %u slots (the most so far)\n", taken,
                draw_light_limit);
    }
}

static void caps_note_meshes(uint32_t asked, uint32_t drawn)
{
    if (asked > drawn && caps_tenth(++caps_mesh_frames))
        fprintf(stderr, "[ngl_vk] [caps] a frame asked for %u mesh draws: the list or its slots couldn't grow (out of "
                "memory), %u drawn, the rest left out (%llu frames so far)\n", asked, drawn,
                (unsigned long long)caps_mesh_frames);
}

void ngl_vk_set_meshes(const struct ngl_vk_mesh_draw *draws, uint32_t count)
{
    const uint32_t asked = count;   /* [acct2-bro] 2026-11-29 C12 */
    uint32_t light_refused = 0;     /* C12 (tr8 merge): left without their lights by the A/B limit */

    if (!vk.draws)
        return;
    finish_frame();     /* the lights' slots */
    /* [rexglue-native thread2] 2026-12-01 drawcut: the list grows to the frame (doubling, kept for the next frames:
     * no allocation per frame once grown); v4: and the slots with it, one a draw. Only a failed allocation leaves
     * draws out, and that is logged. */
    if (count > vk.draw_capacity) {
        uint32_t capacity = vk.draw_capacity;
        struct ngl_vk_mesh_draw *grown;

        while (capacity < count)
            capacity = capacity <= 0x7FFFFFFFu ? capacity * 2u : count;
        grown = (struct ngl_vk_mesh_draw *)realloc(vk.draws, (size_t)capacity * sizeof *vk.draws);
        if (grown) {
            vk.draws = grown;
            vk.draw_capacity = capacity;
            fprintf(stderr, "[ngl_vk] the frame's mesh list grew to %u draws\n", capacity);
        } else {
            count = vk.draw_capacity;
        }
    }
    if (!vk.draw_light_data)
        count = 0;
    else if (grow_draw_slots(count))
        count = vk.draw_slot_capacity;
    if (count)
        memcpy(vk.draws, draws, (size_t)count * sizeof *draws);
    vk.draw_count = count;
    c12_lights_placed = 0;  /* C12 */
    for (uint32_t i = 0; i < count; i++) {
        struct ngl_vk_mesh_draw *d = &vk.draws[i];
        float *slot = vk.draw_light_data + (size_t)i * DRAW_LIGHT_FLOATS;  /* draw i's: slot number i + 1 */
        int own = (d->point_light_count & 0xFFFFu) || d->irradiance_rows == 9 ||
                  fabric_draw(d) ||         /* [rexglue-native] the fabric's numbers ride in the slot too */
                  lens_draw(d) ||           /* [ngl-vk-fixes] place_draw_lights writes lens_cube glass numbers */
                  env_scaled_draw(d) ||     /* [ngl-vk-fixes] place_draw_lights writes env_tint/env_strength */
                  water_draw(d) ||          /* [waw-decomp] and the water's */
                  lookup_draw(d) ||         /* [waw-decomp] and a highlights' lookup's */
                  grid_draw(d) ||           /* [waw-decomp] and the light grid's */
                  world_lookup_draw(d) ||   /* [waw-decomp] and a world surface's lookup */
                  world_normal_draw(d) ||   /* [waw-decomp] 2026-11-11: and its normal map's */
                  detail_add_draw(d);       /* [waw-decomp] and a detail map's */

        resolve_tests(d);   /* [rexglue-native thread2] 2026-12-01 drawcut */
        if (own && c12_lights_placed >= draw_light_limit)
            light_refused++;    /* C12 */
        if (own && place_draw_lights(d, slot)) {
            vk.slot_lights_written[i] = 1;
            c12_lights_placed++;    /* C12 */
        } else if (d->simple_fog) {
            /* [rexglue-native thread2 helper oldclasses] 2026-12-08 batch 10: a cdSimple draw's fog color (ngl_vk.h
             * simple_fog_color) in its slot's vec4 0 (mesh.frag's SIMPLE_FOG), exact floats; such a draw is unlit
             * (no lights of its own), so nothing else of the lights' part is read */
            memset(slot, 0, CUT_FLOATS_AT * sizeof(float));
            slot[0] = d->simple_fog_color[0];
            slot[1] = d->simple_fog_color[1];
            slot[2] = d->simple_fog_color[2];
            vk.slot_lights_written[i] = 1;
        } else if (vk.slot_lights_written[i]) {     /* drawcut v4: an earlier frame's lights there */
            memset(slot, 0, CUT_FLOATS_AT * sizeof(float));
            vk.slot_lights_written[i] = 0;
        }
        put_tests(slot, d);
        put_tint(slot, d);
        put_wind(slot, d);    /* [thread2 f1-wind] */
    }
    caps_note_meshes(asked, count);     /* [acct2-bro] 2026-11-29 C12; drawcut v4 */
    if (light_refused && caps_tenth(++caps_light_frames))   /* [bo1-render] 2026-11-30 C12 (tr8 merge) */
        fprintf(stderr, "[ngl_vk] [caps] %u draws of a frame were drawn without their own lights: the limit of %u "
                "(%llu frames so far)\n", light_refused, draw_light_limit, (unsigned long long)caps_light_frames);
    slots_note(c12_lights_placed, light_refused);   /* [bo1-render] 2026-11-30 C12 */
}

/* The inverse of a 4 x 4 matrix (row by row), in double, by cofactors; 0 when it has none. */
static int inverted(const float m[16], double out[16])
{
    double a[16], cofactor[16], determinant = 0.0;

    for (int i = 0; i < 16; i++)
        a[i] = m[i];
    for (int row = 0; row < 4; row++) {
        for (int column = 0; column < 4; column++) {
            double minor[9];
            int n = 0;

            for (int r = 0; r < 4; r++) {
                for (int c = 0; c < 4; c++) {
                    if (r != row && c != column)
                        minor[n++] = a[r * 4 + c];
                }
            }
            cofactor[row * 4 + column] = ((row + column) & 1 ? -1.0 : 1.0) *
                                         (minor[0] * (minor[4] * minor[8] - minor[5] * minor[7]) -
                                          minor[1] * (minor[3] * minor[8] - minor[5] * minor[6]) +
                                          minor[2] * (minor[3] * minor[7] - minor[4] * minor[6]));
        }
    }
    for (int column = 0; column < 4; column++)
        determinant += a[column] * cofactor[column];
    if (!(determinant > 1e-30 || determinant < -1e-30))
        return 0;
    for (int row = 0; row < 4; row++) {         /* the adjugate (the cofactors transposed) over the determinant */
        for (int column = 0; column < 4; column++)
            out[row * 4 + column] = cofactor[column * 4 + row] / determinant;
    }
    return 1;
}

/* [rexglue-native stlo 2026-11-17] */
void ngl_vk_set_decal_depth_bias(float constant_factor, float slope_factor)
{
    vk.decal_depth_constant = constant_factor;
    vk.decal_depth_slope = slope_factor;
}
