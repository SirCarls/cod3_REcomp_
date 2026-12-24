#include "mesh_store.h"

#include "../ngl_vk_functions.h"

namespace {

uint32_t MeshStore::make(const float *corners, uint32_t corner_count, const uint16_t *indices, uint32_t index_count)
{
    if (!gpu_.device() || !corners || !indices || !corner_count || !index_count)
        return 0;
    if (!numbers_.are_made() && !numbers_.make())
        return 0;

    const uint32_t mesh = numbers_.take(corner_count, index_count);

    if (!mesh)
        return 0;
    const MeshNumbers::Place &place = numbers_.place(mesh);

    if (!geometry_.write_corners(place.first_corner, corners, corner_count) ||
        !geometry_.write_indices(place.first_index, indices, index_count)) {
        numbers_.undo(mesh);
        return 0;
    }
    return mesh;
}

void MeshStore::give_back(uint32_t mesh)
{
    numbers_.give_back(mesh, commands_.frame_being_built());
}

void MeshStore::collect()
{
    if (!commands_.frame_pending() && !commands_.game_frame_open())
        numbers_.free_waiting(commands_.frame_being_built());
}

void MeshStore::forget_all()
{
    numbers_.forget_all();
    geometry_.forget_copies();
}

void MeshStore::draw(const ngl_vk_mesh_draw &draw, uint32_t instance) const
{
    const MeshNumbers::Place &place = numbers_.place(draw.mesh);
    const bool has_fewer = draw.index_count && draw.index_count < place.index_count;
    const uint32_t first_corner = draw.corners ? draw.corners - 1 : place.first_corner;

    vkCmdDrawIndexed(commands_.buffer(), has_fewer ? draw.index_count : place.index_count, 1, place.first_index,
                     (int32_t)first_corner, instance);
}

}  // namespace
