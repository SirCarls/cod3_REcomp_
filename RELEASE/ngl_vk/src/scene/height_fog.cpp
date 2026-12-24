#include "height_fog.h"

namespace {

bool HeightFog::is_used_by(const ngl_vk_mesh_draw &draw)
{
    // only the exponential fog (a start below 0) knows a distance to thin
    return draw.fog[0] < 0.0f && (draw.fog_thinning > 0.0f || draw.fog_distance > 0.0f);
}

void HeightFog::write(float *slot, const ngl_vk_mesh_draw &draw)
{
    float *height_row = slot + FOG_HEIGHT_FLOATS_AT;
    float *numbers = height_row + 4;

    memset(numbers, 0, 4 * sizeof(float));
    if (!is_used_by(draw))
        return;
    // The world matrix takes row vectors (Direct3D's: world = corner x world), so a corner's height is its third column.
    height_row[0] = draw.world[2];
    height_row[1] = draw.world[6];
    height_row[2] = draw.world[10];
    height_row[3] = draw.world[14] - draw.fog_eye_height;
    numbers[0] = draw.fog_thinning;
    numbers[1] = draw.fog_distance;
    numbers[2] = 1.0f;
}

}  // namespace
