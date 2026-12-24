/* Part of ngl_vk.c (included there, in order; lines 5029-5207 of the one-file version): mesh numbers and their room in the vertex and index memory. */

/* [native1201] 2026-12-01 H2c: the meshes' numbers and room (ngl_vk_meshpool.h). A game that never calls
 * ngl_vk_mesh_free gets exactly the old numbers (1, 2, 3 ...), places (each mesh after the last) and refusals. */
static struct nvm_pool mesh_pool;
static int mesh_pool_ready;
/* the pool's tables, in one allocation made with the first mesh (about 5 MB; calloc'd, so its pages are only taken
 * as they are used) and freed by ngl_vk_shutdown: per number 4 x u32 + u64 + u8, two stacks, and the free-block
 * records (at most one a mesh number waiting or free, and one a block left free by a larger block's reuse) */
#define MESH_BLOCK_RECORDS (2u * MAX_MESHES)
static void *mesh_pool_memory;

/* the next `bytes` of the pool's allocation */
static void *mesh_pool_take(uint8_t **at, size_t bytes)
{
    void *part = *at;

    *at += bytes;
    return part;
}

static int mesh_pool_start(void)
{
    const size_t numbers = (size_t)MAX_MESHES + 1u, records = (size_t)MESH_BLOCK_RECORDS + 1u;
    uint8_t *at;

    if (mesh_pool_ready)
        return 0;
    mesh_pool_memory = calloc(1, numbers * (sizeof(uint64_t) + 4u * sizeof(uint32_t) + 1u) +
                                     2u * records * sizeof(struct nvm_block) +
                                     2u * (size_t)MAX_MESHES * sizeof(uint32_t));
    if (!mesh_pool_memory)
        return -1;
    at = (uint8_t *)mesh_pool_memory;
    {   /* the 8-byte parts first, so every part is aligned */
        uint64_t *freed_at = (uint64_t *)mesh_pool_take(&at, numbers * sizeof(uint64_t));
        struct nvm_block *corner_records = (struct nvm_block *)mesh_pool_take(&at, records * sizeof(struct nvm_block));
        struct nvm_block *index_records = (struct nvm_block *)mesh_pool_take(&at, records * sizeof(struct nvm_block));
        uint32_t *first_corner = (uint32_t *)mesh_pool_take(&at, numbers * sizeof(uint32_t));
        uint32_t *corner_block = (uint32_t *)mesh_pool_take(&at, numbers * sizeof(uint32_t));
        uint32_t *first_index = (uint32_t *)mesh_pool_take(&at, numbers * sizeof(uint32_t));
        uint32_t *index_block = (uint32_t *)mesh_pool_take(&at, numbers * sizeof(uint32_t));
        uint32_t *waiting = (uint32_t *)mesh_pool_take(&at, (size_t)MAX_MESHES * sizeof(uint32_t));
        uint32_t *free_numbers = (uint32_t *)mesh_pool_take(&at, (size_t)MAX_MESHES * sizeof(uint32_t));
        uint8_t *state = (uint8_t *)mesh_pool_take(&at, numbers);

        nvm_init(&mesh_pool, MAX_MESHES, MESH_CORNERS - 2 * FRAME_CORNERS, MESH_INDICES, first_corner, corner_block,
                 first_index, index_block, freed_at, state, waiting, free_numbers, corner_records, index_records,
                 MESH_BLOCK_RECORDS);
    }
    mesh_pool_ready = 1;
    return 0;
}

/* ngl_vk_shutdown: a restart starts the meshes from number 1 and room 0 again, as before (the counts go too) */
static void mesh_pool_release(void)
{
    free(mesh_pool_memory);
    mesh_pool_memory = NULL;
    mesh_pool_ready = 0;
    memset(&mesh_pool, 0, sizeof mesh_pool);
}

/* the numbers the rest of ngl_vk reads, as the pool has them */
static void mesh_pool_sync(void)
{
    vk.mesh_count = mesh_pool.count;
    vk.corners_used = mesh_pool.corners.top;
    vk.indices_used = mesh_pool.indices.top;
}

/* every mesh forgotten (ngl_vk_forget, ngl_vk_forget_meshes) */
static void mesh_pool_forget(void)
{
    if (mesh_pool_ready)
        nvm_reset(&mesh_pool);
    mesh_pool_sync();
}

/* At the start of a frame's commands, right after finish_frame (with pool_collect): meshes given back two frames ago
 * or more give their room and numbers back (no frame on the GPU or being recorded can draw them then). */
static void mesh_collect(void)
{
    if (!mesh_pool_ready || !mesh_pool.waiting_count || vk.frame_pending || vk.low_frame_open)
        return;
    nvm_collect(&mesh_pool, vk.frames_done + 1);
}

uint32_t ngl_vk_mesh(const float *corners, uint32_t corner_count, const uint16_t *indices, uint32_t index_count)
{
    uint32_t n, first_corner, first_index;

    if (!vk.device || !corners || !indices || !corner_count || !index_count)
        return 0;
    if (mesh_pool_start())
        return 0;
    n = nvm_make(&mesh_pool, corner_count, index_count);
    if (!n)
        return 0;
    first_corner = mesh_pool.first_corner[n];
    first_index = mesh_pool.first_index[n];
    if (vk.geometry_on_gpu) {
        if (stage(0, (VkDeviceSize)first_corner * CORNER_FLOATS * sizeof(float), corners,
                  (VkDeviceSize)corner_count * CORNER_FLOATS * sizeof(float)) ||
            stage(1, (VkDeviceSize)first_index * sizeof(uint16_t), indices,
                  (VkDeviceSize)index_count * sizeof(uint16_t))) {
            nvm_unmake(&mesh_pool, n);
            mesh_pool_sync();
            return 0;
        }
    } else {
        memcpy(vk.mesh_corner_data + (size_t)first_corner * CORNER_FLOATS, corners,
               (size_t)corner_count * CORNER_FLOATS * sizeof(float));
        memcpy(vk.mesh_index_data + first_index, indices, (size_t)index_count * sizeof(uint16_t));
    }
    vk.meshes[n].first_corner = first_corner;
    vk.meshes[n].first_index = first_index;
    vk.meshes[n].index_count = index_count;
    mesh_pool_sync();
    return n;
}

/* [native1201] 2026-12-01 H2c: see ngl_vk.h. Its room and number are reused only once no frame that may draw it can
 * still be on the GPU (mesh_collect); meanwhile a draw that names it draws nothing (no indices). */
void ngl_vk_mesh_free(uint32_t mesh)
{
    if (!vk.device || !mesh_pool_ready || !mesh || mesh > mesh_pool.count || mesh_pool.state[mesh] != NVM_LIVE) {
        mesh_pool.counts.free_ignored++;
        return;
    }
    nvm_free(&mesh_pool, mesh, vk.frames_done + 1);
    vk.meshes[mesh].index_count = 0;
}

void ngl_vk_mesh_pool(struct ngl_vk_mesh_counts *out)
{
    if (!out)
        return;
    memset(out, 0, sizeof *out);
    out->corner_room = MESH_CORNERS - 2 * FRAME_CORNERS;
    out->index_room = MESH_INDICES;
    if (!mesh_pool_ready)
        return;
    out->made = mesh_pool.counts.made;
    out->freed = mesh_pool.counts.freed;
    out->reused_numbers = mesh_pool.counts.reused_numbers;
    out->reused_blocks = mesh_pool.counts.reused_blocks;
    out->refused = mesh_pool.counts.refused;
    out->free_ignored = mesh_pool.counts.free_ignored;
    out->lost_blocks = mesh_pool.counts.lost_blocks;
    out->highest = mesh_pool.count;
    out->waiting = mesh_pool.waiting_count;
    out->free_numbers = mesh_pool.free_count;
    out->corner_top = mesh_pool.corners.top;
    out->free_corners = mesh_pool.corners.free_units;
    out->index_top = mesh_pool.indices.top;
    out->free_indices = mesh_pool.indices.free_units;
}

uint32_t ngl_vk_frame_corners(const float *corners, uint32_t corner_count)
{
    /* side214: no wait for the GPU: the last frame, which it may still draw, read the other half */
    uint32_t first = MESH_CORNERS - (2u - vk.frame_corner_half) * FRAME_CORNERS + vk.frame_corners_used;

    if (!vk.mesh_corners || !corners || !corner_count || corner_count > FRAME_CORNERS - vk.frame_corners_used)
        return 0;
    if (vk.geometry_on_gpu) {   /* side220: copied in at the start of this frame's draw */
        if (stage(0, (VkDeviceSize)first * CORNER_FLOATS * sizeof(float), corners,
                  (VkDeviceSize)corner_count * CORNER_FLOATS * sizeof(float)))
            return 0;
    } else {
        memcpy(vk.mesh_corner_data + (size_t)first * CORNER_FLOATS, corners,
               (size_t)corner_count * CORNER_FLOATS * sizeof(float));
    }
    vk.frame_corners_used += corner_count;
    vk.frame_corners_written = 1;
    return first + 1;
}

static int inverted(const float m[16], double out[16]);
