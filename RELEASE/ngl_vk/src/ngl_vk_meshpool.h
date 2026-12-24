/* ngl_vk_meshpool.h - [native1201] 2026-12-01 H2c: mesh numbers and their room, with meshes given back one at a time.
 *
 * Plain C, no Vulkan (and no other graphics API): ngl_vk.c keeps one of these for its meshes, and a host test
 * (native1201 H2c test/meshpool_test.c) runs the very same code without a GPU.
 *
 * Two kinds of room, the meshes' corners and their indices, each a line of units from 0 up to its room. A mesh takes
 * one block of each. Without ngl_vk_mesh_free nothing changes: a block is taken from the top of what is used ("top"),
 * and mesh numbers go 1, 2, 3 ... as before, so a game that never gives a mesh back sees exactly the old numbers,
 * places and refusals.
 *
 * Given back (nvm_free): the number and its blocks wait until no frame that may draw the mesh can still be on the GPU
 * (nvm_collect, with ngl_vk's own frame serials, at the start of a frame after its fence wait: the texture pool's rule,
 * ngl_vk.c's pools1128 comment). Then the blocks go on free lists by size class and the number on a free-number stack.
 * A new mesh takes its blocks from the free lists when one fits (best fit within its size class, else any block of a
 * larger class), otherwise from the top. Blocks are never split or merged, so a block stays the size it was made with.
 *
 * Steady state: a block of size s is on the list of class(s). A request of size s first looks at class(s) for the
 * smallest block >= s. So a request for a size that a waiting-out block has exactly (the same asset streamed in again)
 * always finds a block of exactly that size if one is free, and the top doesn't move (README: the exchange argument).
 * The top grows only by requests no free block can take, so it is bounded by the most units ever taken at once by live
 * and waiting meshes plus free blocks of other sizes; repeating the same streaming cycle adds nothing after the first.
 */
#ifndef NGL_VK_MESHPOOL_H
#define NGL_VK_MESHPOOL_H

#include <stdint.h>
#include <string.h>

#define NVM_CLASSES 128u    /* size classes: 4 a power of two (1 + 4 x 30 + 3 < 128) */

struct nvm_block {          /* a free block: its first unit, its size, the next on its list (0: none) */
    uint32_t first, size, next;
};

struct nvm_room {           /* one kind of room (corners or indices) */
    uint32_t room;          /* units there is room for */
    uint32_t top;           /* units below it are taken or on a free list */
    uint32_t heads[NVM_CLASSES];        /* each class's free list (a record number, 0: empty) */
    uint64_t nonempty[2];   /* bit c: class c's list has a block */
    struct nvm_block *records;          /* records[1..record_room]: free blocks; spare ones chained from spare */
    uint32_t record_room, spare, records_made;  /* records 1 .. records_made used since the reset; spare: given back */
    uint64_t free_units;    /* units on the free lists */
};

enum { NVM_LIVE = 0, NVM_WAITING = 1, NVM_FREE = 2 };

struct nvm_counts {
    uint64_t made, freed, reused_numbers, reused_blocks, refused, free_ignored, lost_blocks;
};

struct nvm_pool {
    uint32_t max_meshes;    /* numbers 1 .. max_meshes */
    uint32_t count;         /* the highest number given out */
    /* per number (arrays of max_meshes + 1, the caller's memory) */
    uint32_t *first_corner, *corner_block, *first_index, *index_block;
    uint64_t *freed_at;
    uint8_t *state;
    uint32_t *waiting, waiting_count;   /* NVM_WAITING numbers, oldest first */
    uint32_t *free_numbers, free_count; /* NVM_FREE numbers */
    struct nvm_room corners, indices;
    struct nvm_counts counts;
};

/* The size class of a block or request of size units (>= 1): 0 for 1-3, then 4 a power of two. */
static uint32_t nvm_class(uint32_t size)
{
    uint32_t k = 31u;

    if (size < 4u)
        return 0u;
    while (!(size >> k))
        k--;
    return 1u + (k - 2u) * 4u + ((size >> (k - 2u)) & 3u);
}

/* O(1): the records are handed out lazily (records_made), so a reset touches none of them */
static void nvm_room_reset(struct nvm_room *r)
{
    r->top = 0;
    memset(r->heads, 0, sizeof r->heads);
    r->nonempty[0] = r->nonempty[1] = 0;
    r->spare = 0;
    r->records_made = 0;
    r->free_units = 0;
}

static void nvm_room_init(struct nvm_room *r, uint32_t room, struct nvm_block *records, uint32_t record_room)
{
    r->room = room;
    r->records = records;
    r->record_room = record_room;
    nvm_room_reset(r);
}

/* A free block of at least size units, taken off its list: 1 and its first unit and size, else 0. */
static int nvm_take(struct nvm_room *r, uint32_t size, uint32_t *first, uint32_t *block)
{
    uint32_t c = nvm_class(size), at, before = 0, best = 0, best_before = 0;

    /* its own class: the smallest block that is big enough (an exact one when there is one) */
    for (at = r->heads[c]; at; before = at, at = r->records[at].next) {
        if (r->records[at].size >= size && (!best || r->records[at].size < r->records[best].size)) {
            best = at;
            best_before = before;
            if (r->records[at].size == size)
                break;
        }
    }
    if (!best) {    /* a larger class: every block there is bigger than any request of class c */
        uint32_t d;

        for (d = c + 1u; d < NVM_CLASSES; d++) {
            if (r->nonempty[d >> 6] >> (d & 63u) & 1u) {
                c = d;
                best = r->heads[d];
                best_before = 0;
                break;
            }
        }
    }
    if (!best)
        return 0;
    if (best_before)
        r->records[best_before].next = r->records[best].next;
    else
        r->heads[c] = r->records[best].next;
    if (!r->heads[c])
        r->nonempty[c >> 6] &= ~((uint64_t)1 << (c & 63u));
    *first = r->records[best].first;
    *block = r->records[best].size;
    r->free_units -= r->records[best].size;
    r->records[best].next = r->spare;
    r->spare = best;
    return 1;
}

/* A block back on its class's list. 0 when there is no record left for it (it is then lost until a reset). */
static int nvm_give(struct nvm_room *r, uint32_t first, uint32_t size)
{
    uint32_t c, at;

    if (!size)
        return 1;
    if (r->spare) {     /* a record given back by nvm_take */
        at = r->spare;
        r->spare = r->records[at].next;
    } else if (r->records_made < r->record_room) {  /* one never used since the last reset */
        at = ++r->records_made;
    } else {
        return 0;
    }
    c = nvm_class(size);
    r->records[at].first = first;
    r->records[at].size = size;
    r->records[at].next = r->heads[c];
    r->heads[c] = at;
    r->nonempty[c >> 6] |= (uint64_t)1 << (c & 63u);
    r->free_units += size;
    return 1;
}

/* Room for size units: a free block (2), else the top (1), with the place and the block's size; 0: no room. */
static int nvm_room_get(struct nvm_room *r, uint32_t size, uint32_t *first, uint32_t *block)
{
    if (nvm_take(r, size, first, block))
        return 2;
    if (size > r->room - r->top)
        return 0;
    *first = r->top;
    *block = size;
    r->top += size;
    return 1;
}

/* A block just taken and not used after all: back to the top when it is the top's last, else on its list. */
static void nvm_room_put_back(struct nvm_room *r, uint32_t first, uint32_t block, uint64_t *lost)
{
    if (first + block == r->top)
        r->top = first;
    else if (!nvm_give(r, first, block))
        (*lost)++;
}

static void nvm_init(struct nvm_pool *p, uint32_t max_meshes, uint32_t corner_room, uint32_t index_room,
                     uint32_t *first_corner, uint32_t *corner_block, uint32_t *first_index, uint32_t *index_block,
                     uint64_t *freed_at, uint8_t *state, uint32_t *waiting, uint32_t *free_numbers,
                     struct nvm_block *corner_records, struct nvm_block *index_records, uint32_t record_room)
{
    memset(p, 0, sizeof *p);
    p->max_meshes = max_meshes;
    p->first_corner = first_corner;
    p->corner_block = corner_block;
    p->first_index = first_index;
    p->index_block = index_block;
    p->freed_at = freed_at;
    p->state = state;
    p->waiting = waiting;
    p->free_numbers = free_numbers;
    nvm_room_init(&p->corners, corner_room, corner_records, record_room);
    nvm_room_init(&p->indices, index_room, index_records, record_room);
}

/* Every mesh forgotten (ngl_vk_forget, ngl_vk_forget_meshes): numbers from 1 again, all room free. Counts kept. */
static void nvm_reset(struct nvm_pool *p)
{
    p->count = 0;
    p->waiting_count = 0;
    p->free_count = 0;
    nvm_room_reset(&p->corners);
    nvm_room_reset(&p->indices);
}

/* A new mesh's number and places (0: no room; nothing taken then). */
static uint32_t nvm_make(struct nvm_pool *p, uint32_t corners, uint32_t indices)
{
    uint32_t n, fc, cb, fi, ib;
    int got_c, got_i;

    if (!corners || !indices || (!p->free_count && p->count == p->max_meshes))
        goto refused;
    got_c = nvm_room_get(&p->corners, corners, &fc, &cb);
    if (!got_c)
        goto refused;
    got_i = nvm_room_get(&p->indices, indices, &fi, &ib);
    if (!got_i) {
        nvm_room_put_back(&p->corners, fc, cb, &p->counts.lost_blocks);
        goto refused;
    }
    p->counts.reused_blocks += (uint64_t)(got_c == 2) + (uint64_t)(got_i == 2);
    if (p->free_count) {
        n = p->free_numbers[--p->free_count];
        p->counts.reused_numbers++;
    } else {
        n = ++p->count;
    }
    p->first_corner[n] = fc;
    p->corner_block[n] = cb;
    p->first_index[n] = fi;
    p->index_block[n] = ib;
    p->state[n] = NVM_LIVE;
    p->counts.made++;
    return n;
refused:
    p->counts.refused++;
    return 0;
}

/* The mesh just made (nvm_make) and never drawn, undone at once (its upload failed): blocks and number back. */
static void nvm_unmake(struct nvm_pool *p, uint32_t n)
{
    nvm_room_put_back(&p->indices, p->first_index[n], p->index_block[n], &p->counts.lost_blocks);
    nvm_room_put_back(&p->corners, p->first_corner[n], p->corner_block[n], &p->counts.lost_blocks);
    p->corner_block[n] = p->index_block[n] = 0;
    p->counts.made--;
    if (n == p->count) {
        p->count--;
    } else {
        p->state[n] = NVM_FREE;
        p->free_numbers[p->free_count++] = n;
    }
}

/* Mesh n given back while the frame with serial `serial` is being built. Ignored (counted) unless n is live. */
static void nvm_free(struct nvm_pool *p, uint32_t n, uint64_t serial)
{
    if (!n || n > p->count || p->state[n] != NVM_LIVE) {
        p->counts.free_ignored++;
        return;
    }
    p->state[n] = NVM_WAITING;
    p->freed_at[n] = serial;
    p->waiting[p->waiting_count++] = n;
    p->counts.freed++;
}

/* At the start of the frame with serial `now`, after the wait for the frame before it: the meshes given back two
 * serials ago or more (no frame on the GPU or being recorded can draw them) give their blocks and numbers back. */
static void nvm_collect(struct nvm_pool *p, uint64_t now)
{
    uint32_t i, kept = 0;

    for (i = 0; i < p->waiting_count; i++) {
        uint32_t n = p->waiting[i];

        if (p->freed_at[n] + 2u <= now) {
            if (!nvm_give(&p->corners, p->first_corner[n], p->corner_block[n]))
                p->counts.lost_blocks++;
            if (!nvm_give(&p->indices, p->first_index[n], p->index_block[n]))
                p->counts.lost_blocks++;
            p->corner_block[n] = p->index_block[n] = 0;
            p->state[n] = NVM_FREE;
            p->free_numbers[p->free_count++] = n;
        } else {
            p->waiting[kept++] = n;
        }
    }
    p->waiting_count = kept;
}

#endif /* NGL_VK_MESHPOOL_H */
