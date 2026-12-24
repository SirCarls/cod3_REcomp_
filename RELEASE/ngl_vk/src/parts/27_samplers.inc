/* Part of ngl_vk.c (included there, in order; lines 6853-7330 of the one-file version): samplers by filter, address mode and anisotropy. */

/* [acct2-bro] 2026-11-28 bro1128 F5: the draws' own texture filters (ngl_vk.h filter). Made at the first filtered draw
 * (nothing before: a game that never sets the field gets no sampler, pool or set): a point and a bilinear sampler
 * (the nearest level), each 2D texture's set for each, written at its first use with that filter and again after
 * ngl_vk_forget gives the number out anew (forget waits for the GPU first, so no set is rewritten while a frame may
 * read it). A per-texture free (pools1128's LRU) clears filters.written[.][n] in pool_destroy (integ1128). */
enum { FILTER_POINT, FILTER_BILINEAR, FILTER_KINDS };
static struct {
    VkSampler sampler[FILTER_KINDS];
    VkDescriptorPool pool;
    VkDescriptorSet set[FILTER_KINDS][MAX_TEXTURES + 1];
    uint8_t written[FILTER_KINDS][MAX_TEXTURES + 1];
    int failed;
} filters;

static int make_filters(void)
{
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, FILTER_KINDS * (MAX_TEXTURES + 1) };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };

    for (int k = 0; k < FILTER_KINDS; k++) {
        sampler_info.magFilter = k == FILTER_POINT ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        sampler_info.minFilter = sampler_info.magFilter;
        sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;     /* Direct3D's MIPFILTER POINT */
        sampler_info.maxLod = VK_LOD_CLAMP_NONE;
        sampler_info.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;     /* as vk.sampler (the shader wraps) */
        sampler_info.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        CHECK(vkCreateSampler(vk.device, &sampler_info, NULL, &filters.sampler[k]));
    }
    pool_info.maxSets = FILTER_KINDS * (MAX_TEXTURES + 1);
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(vk.device, &pool_info, NULL, &filters.pool));
    fprintf(stderr, "[ngl_vk] the draws' own texture filters (point, bilinear with the nearest level) are made\n");
    return 0;
}

/* Texture n's set for a draw's filter: its own (as before) unless the filter is one of the tags and n a 2D texture. */
static VkDescriptorSet filtered_set(uint32_t n, uint32_t filter)
{
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    int k = filter == NGL_VK_FILTER_POINT ? FILTER_POINT : filter == NGL_VK_FILTER_BILINEAR ? FILTER_BILINEAR : -1;

    if (k < 0 || !n || n > vk.texture_count || vk.textures[n].cube || !vk.textures[n].view || vk.aniso_sampler ||
        filters.failed)
        return vk.textures[n].set;
    if (!filters.pool && make_filters()) {
        filters.failed = 1;
        fprintf(stderr, "[ngl_vk] the draws' own texture filters couldn't be made: every texture as before\n");
        return vk.textures[n].set;
    }
    if (!filters.set[k][n]) {
        set_info.descriptorPool = filters.pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        if (vkAllocateDescriptorSets(vk.device, &set_info, &filters.set[k][n]) != VK_SUCCESS) {
            filters.set[k][n] = VK_NULL_HANDLE;
            return vk.textures[n].set;
        }
    }
    if (!filters.written[k][n]) {
        image_info.sampler = filters.sampler[k];
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = filters.set[k][n];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
        filters.written[k][n] = 1;
    }
    return filters.set[k][n];
}

/* [acct2-bro] 2026-11-29 audit C11: the draws' own addressing (ngl_vk.h address). Made at the first draw that asks
 * for it (a game that never sets the field gets nothing): a repeating sampler and one that reads transparent black
 * past the edge, each as vk.sampler otherwise (linear, its levels blended), and each again with ngl_vk_set_anisotropy's
 * filtering for a texture with smaller levels when that is in use (as the texture's own set chooses, mipped). Each 2D
 * texture's set for each, written at its first use and again after a per-texture free or ngl_vk_forget, as
 * filtered_set's. */
enum { ADDRESS_REPEAT, ADDRESS_BORDER, ADDRESS_KINDS };
static struct {
    VkSampler sampler[ADDRESS_KINDS][2];        /* [kind][anisotropic] */
    VkDescriptorPool pool;
    VkDescriptorSet set[ADDRESS_KINDS][MAX_TEXTURES + 1];
    uint8_t written[ADDRESS_KINDS][MAX_TEXTURES + 1];
    uint8_t mipped[MAX_TEXTURES + 1];           /* written with the texture: it has smaller levels */
    int failed;
} addresses;

static int make_addresses(void)
{
    VkSamplerCreateInfo sampler_info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                       ADDRESS_KINDS * (MAX_TEXTURES + 1) };
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };

    for (int k = 0; k < ADDRESS_KINDS; k++) {
        for (int aniso = 0; aniso < 2; aniso++) {
            VkSamplerAddressMode mode = k == ADDRESS_REPEAT ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                                            : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;

            if (aniso && !vk.aniso_sampler)
                continue;
            sampler_info.magFilter = VK_FILTER_LINEAR;      /* as vk.sampler */
            sampler_info.minFilter = VK_FILTER_LINEAR;
            sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            sampler_info.maxLod = VK_LOD_CLAMP_NONE;
            sampler_info.addressModeU = sampler_info.addressModeV = sampler_info.addressModeW = mode;
            sampler_info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;    /* Direct3D's border color 0 */
            sampler_info.anisotropyEnable = aniso ? VK_TRUE : VK_FALSE;
            sampler_info.maxAnisotropy = aniso ? vk.anisotropy : 0.0f;
            CHECK(vkCreateSampler(vk.device, &sampler_info, NULL, &addresses.sampler[k][aniso]));
        }
    }
    pool_info.maxSets = ADDRESS_KINDS * (MAX_TEXTURES + 1);
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    CHECK(vkCreateDescriptorPool(vk.device, &pool_info, NULL, &addresses.pool));
    fprintf(stderr, "[ngl_vk] the draws' own texture addressing (repeat, transparent border) is made\n");
    return 0;
}

/* Texture n's set for a field's address code: the repeating or the bordered one for WRAP and BORDER (BORDER only
 * where border is 1: the base texture), else fallback (the set as draw_meshes chose it). */
static VkDescriptorSet addressed_set(uint32_t n, uint32_t code, int border, VkDescriptorSet fallback)
{
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    int k = code == NGL_VK_ADDRESS_WRAP ? ADDRESS_REPEAT : code == NGL_VK_ADDRESS_BORDER && border ? ADDRESS_BORDER
                                                                                                  : -1;

    if (k < 0 || !n || n > vk.texture_count || vk.textures[n].cube || !vk.textures[n].view || addresses.failed)
        return fallback;
    if (!addresses.pool && make_addresses()) {
        addresses.failed = 1;
        fprintf(stderr, "[ngl_vk] the draws' own texture addressing couldn't be made: every texture as before\n");
        return fallback;
    }
    if (!addresses.set[k][n]) {
        set_info.descriptorPool = addresses.pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        if (vkAllocateDescriptorSets(vk.device, &set_info, &addresses.set[k][n]) != VK_SUCCESS) {
            addresses.set[k][n] = VK_NULL_HANDLE;
            return fallback;
        }
    }
    if (!addresses.written[k][n]) {
        int aniso = addresses.mipped[n] && addresses.sampler[k][1];

        image_info.sampler = addresses.sampler[k][aniso];
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = addresses.set[k][n];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
        addresses.written[k][n] = 1;
    }
    return addresses.set[k][n];
}

/* [rexglue-native thread2] 2026-12-01 aniso-live: a sampler as vk.sampler (linear, its levels blended) with `mode`
 * addressing and `most` samples of anisotropy: vk.aniso_sampler (CLAMP_TO_EDGE, as make_pipeline makes it) and
 * addresses.sampler[k][1] (REPEAT, CLAMP_TO_BORDER, as make_addresses makes them). The border color is transparent
 * black for all three (make_pipeline leaves it 0, which is VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK). */
static VkResult make_aniso_sampler(VkSamplerAddressMode mode, float most, VkSampler *made)
{
    VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };

    info.magFilter = VK_FILTER_LINEAR;
    info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.maxLod = VK_LOD_CLAMP_NONE;
    info.addressModeU = info.addressModeV = info.addressModeW = mode;
    info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    info.anisotropyEnable = VK_TRUE;
    info.maxAnisotropy = most;
    *made = VK_NULL_HANDLE;
    return vkCreateSampler(vk.device, &info, NULL, made);
}

/* [rexglue-native thread2] 2026-12-01 aniso-live: ngl_vk_set_anisotropy_live's change, at the start of a frame (draw
 * and ngl_vk_begin_frame, right after finish_frame and pool_collect, before anything is recorded). Only once the GPU
 * is done with every earlier frame: ngl_vk keeps one frame in flight, all of its work signals vk.done, and
 * finish_frame has just waited for it; the fence is asked again with a 0 ns wait. Not signalled (a wait that timed
 * out): tried again at the next frame start; after 2 such misses, the next start waits on that one fence (WAIT_NS),
 * so the change can't starve at any frame rate. Never a device-wide wait. The stderr line gives the frames from the
 * change to the apply, the apply's time in ms (the fence wait included) and the sets written again.
 * What holds the anisotropic samples (ngl_vk_set_anisotropy's), and so is made again here:
 *   - vk.aniso_sampler, in the set of every 2D texture with smaller levels (vk.textures[n].set, written by the RGBA
 *     and the block uploads): written again here, each to the new sampler, or to vk.sampler when there is none now;
 *   - addresses.sampler[k][1], its repeating and bordered twins (made with vk.anisotropy), in addresses.set[k][n]:
 *     made again (or none), and every addresses.set marked unwritten, so addressed_set writes each again at its
 *     next use (as pool_destroy and ngl_vk_forget do for a new view).
 * What doesn't: the sampled kinds (weapon-p1) take their samples from their kind and the floor, followed live
 * already; filtered_set is skipped while vk.aniso_sampler exists, so turning it on or off just switches that (as the
 * player's choice at the start would have); the cubes, the picture and ngl_vk's own targets use vk.sampler.
 * All or nothing: the new samplers are made first; if one fails, those made are destroyed and the old ones stay.
 * The old samplers are destroyed last, after every set that named them has been written again or is marked for it. */
static void apply_anisotropy(void)
{
    VkDescriptorImageInfo image_info;
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkSampler made = VK_NULL_HANDLE, made_twin[ADDRESS_KINDS] = { VK_NULL_HANDLE };
    VkSampler old = vk.aniso_sampler, old_twin[ADDRESS_KINDS];
    const float was = vk.aniso_sampler ? vk.anisotropy : 1.0f;
    float most = 1.0f;
    int want, k;
    uint32_t n, written = 0;
    uint64_t started;

    if (!anisotropy_change_pending || !vk.device || vk.low_frame_open || vk.frame_pending)
        return;
    started = now_ns();
    /* (a wait of 0 ns: vkGetFenceStatus isn't in ngl_vk_functions.h; the depth probe asks the same way) */
    if (vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, 0) != VK_SUCCESS) {
        if (anisotropy_fence_misses < 2 || !vk.frames_done) {   /* (no frame submitted yet: nothing to wait for) */
            if (anisotropy_fence_misses < 2)
                anisotropy_fence_misses++;
            return;     /* not done yet: the next frame's start asks again */
        }
        /* the third start: wait on this one fence (vk.done only, never the device) */
        if (vkWaitForFences(vk.device, 1, &vk.done, VK_TRUE, WAIT_NS) != VK_SUCCESS) {
            fprintf(stderr, "[ngl_vk] aniso-live: the frame's fence didn't signal in %llu s: the change waits\n",
                    WAIT_NS / 1000000000ull);
            return;     /* (a lost device: F1 says so; asked again at the next start) */
        }
    }
    anisotropy_change_pending = 0;
    anisotropy_fence_misses = 0;
    want = vk.anisotropy_feature && anisotropy_asked > 1.0f;
    if (want) {     /* as make_pipeline: the GPU's own most if that is less */
        VkPhysicalDeviceProperties gpu;

        vkGetPhysicalDeviceProperties(vk.gpu, &gpu);
        most = anisotropy_asked < gpu.limits.maxSamplerAnisotropy ? anisotropy_asked : gpu.limits.maxSamplerAnisotropy;
        if (most < 1.0f)
            most = 1.0f;
    }
    if (want == (old != VK_NULL_HANDLE) && (!want || most == vk.anisotropy))
        return;     /* the samplers in use already give it */

    if (want && make_aniso_sampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, most, &made) != VK_SUCCESS)
        made = VK_NULL_HANDLE;
    for (k = 0; k < ADDRESS_KINDS && want && made && addresses.pool; k++) {
        if (make_aniso_sampler(k == ADDRESS_REPEAT ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                                   : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER,
                               most, &made_twin[k]) != VK_SUCCESS) {
            made_twin[k] = VK_NULL_HANDLE;
            vkDestroySampler(vk.device, made, NULL);
            made = VK_NULL_HANDLE;
        }
    }
    if (want && !made) {
        for (k = 0; k < ADDRESS_KINDS; k++)
            vkDestroySampler(vk.device, made_twin[k], NULL);    /* (VK_NULL_HANDLE: nothing) */
        fprintf(stderr, "[ngl_vk] aniso-live: anisotropic filtering %g couldn't be made: %g stays\n",
                (double)most, (double)was);
        return;
    }

    /* the new ones in */
    vk.aniso_sampler = made;
    vk.anisotropy = want ? most : 1.0f;
    for (k = 0; k < ADDRESS_KINDS; k++) {
        old_twin[k] = addresses.sampler[k][1];
        addresses.sampler[k][1] = made_twin[k];
    }
    memset(addresses.written, 0, sizeof addresses.written);
    /* every 2D texture's own set that chose by its levels (the uploads: level_count > 1 and vk.aniso_sampler) */
    image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &image_info;
    for (n = 1; n <= vk.texture_count; n++) {
        if (!vk.textures[n].set || !vk.textures[n].view || vk.textures[n].cube || !addresses.mipped[n])
            continue;   /* no image (given back: the grey picture, vk.sampler), a cube, or one level: vk.sampler */
        image_info.sampler = made ? made : vk.sampler;
        image_info.imageView = vk.textures[n].view;
        write.dstSet = vk.textures[n].set;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
        written++;
    }
    /* the old ones out, now that no set in use names them and no frame that used them is on the GPU */
    vkDestroySampler(vk.device, old, NULL);
    for (k = 0; k < ADDRESS_KINDS; k++)
        vkDestroySampler(vk.device, old_twin[k], NULL);
    fprintf(stderr, "[ngl_vk] aniso-live: anisotropic filtering %g (was %g; 1: none): %llu frames after the change, "
            "%.3f ms, %u texture sets written again\n", (double)vk.anisotropy, (double)was,
            (unsigned long long)(vk.frames_done - anisotropy_change_frame), (double)(now_ns() - started) / 1e6,
            written);
}

/* A field's code (NGL_VK_ADDRESS_AT_* shift) of a draw whose address carries the tag; AS_BEFORE otherwise */
/* [rexglue-native thread2] 2026-12-01 weapon-p1: the draws' own sampling (ngl_vk.h sampling_tag): each texture field
 * read with the filter its game asks for (nearest or linear between levels and inside one, its anisotropy raised to
 * ngl_vk_set_anisotropy_floor's) and the address its address field asks for. A sampler per kind (3 addressings x 2
 * level filters x 2 texel filters x 5 anisotropies), made at its first use; each 2D texture keeps up to
 * SAMPLED_SLOTS sets, one per kind it is drawn with, written at its first use. A slot is given to another kind only
 * when no draw of the frame being recorded has bound it (the frame before is done: finish_frame waited for it before
 * this one records), so a set is never rewritten under a command buffer that uses it. A setting change (the floor)
 * only makes new kinds: nothing is remade. Cleared as filtered_set's (a per-texture free, ngl_vk_forget). */
enum { SAMPLED_EDGE, SAMPLED_REPEAT, SAMPLED_BORDER, SAMPLED_ADDRESSINGS };
#define SAMPLED_ANISO_STEPS 5       /* none, 2, 4, 8, 16 (NGL_VK_ANISO_*) */
#define SAMPLED_KINDS (SAMPLED_ADDRESSINGS * 2 * 2 * SAMPLED_ANISO_STEPS)
#define SAMPLED_SLOTS 4
static struct {
    VkSampler sampler[SAMPLED_KINDS];
    VkDescriptorPool pool;
    VkDescriptorSet set[MAX_TEXTURES + 1][SAMPLED_SLOTS];
    uint8_t kind[MAX_TEXTURES + 1][SAMPLED_SLOTS];      /* the kind + 1; 0: the slot is free */
    uint8_t written[MAX_TEXTURES + 1][SAMPLED_SLOTS];
    uint64_t bound[MAX_TEXTURES + 1][SAMPLED_SLOTS];    /* the frame that last bound it */
    float device_most;                                  /* the device's maxSamplerAnisotropy (0: not read yet) */
    int failed, said_full;
} sampled;

/* NGL_VK_ANISO_* for a number of samples (1 or less: none) */
static uint32_t aniso_step(float most)
{
    return most >= 16.0f ? 4u : most >= 8.0f ? 3u : most >= 4.0f ? 2u : most >= 2.0f ? 1u : 0u;
}

static VkSampler sampled_sampler(uint32_t kind)
{
    VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    const uint32_t aniso = kind % SAMPLED_ANISO_STEPS, nearest = kind / SAMPLED_ANISO_STEPS % 2u;
    const uint32_t mip_nearest = kind / (SAMPLED_ANISO_STEPS * 2u) % 2u;
    const uint32_t addressing = kind / (SAMPLED_ANISO_STEPS * 4u);
    const VkSamplerAddressMode mode = addressing == SAMPLED_REPEAT   ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                      : addressing == SAMPLED_BORDER ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER
                                                                     : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;

    if (sampled.sampler[kind])
        return sampled.sampler[kind];
    info.magFilter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    info.minFilter = info.magFilter;
    info.mipmapMode = mip_nearest ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.maxLod = VK_LOD_CLAMP_NONE;
    info.addressModeU = info.addressModeV = info.addressModeW = mode;
    info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;    /* Direct3D's border color 0, as addressed_set */
    if (aniso && vk.anisotropy_feature) {
        const float asked = (float)(1u << aniso);

        info.anisotropyEnable = VK_TRUE;
        info.maxAnisotropy = asked < sampled.device_most ? asked : sampled.device_most;
    }
    if (vkCreateSampler(vk.device, &info, NULL, &sampled.sampler[kind]) != VK_SUCCESS)
        sampled.sampler[kind] = VK_NULL_HANDLE;
    return sampled.sampler[kind];
}

/* Texture n's set for a field's sampling byte and address code (border: BORDER honored, the base texture only);
 * a field that isn't told keeps the address field's choice (addressed_set), or fallback */
static VkDescriptorSet sampled_set(uint32_t n, uint32_t byte, uint32_t code, int border, VkDescriptorSet fallback)
{
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    VkDescriptorImageInfo image_info;
    const uint64_t frame = vk.frames_done + 1;
    uint32_t aniso = (byte >> NGL_VK_SAMPLING_ANISO_SHIFT) & 7u, kind, addressing;
    int slot = -1;

    if (!(byte & NGL_VK_SAMPLING_TOLD))
        return addressed_set(n, code, border, fallback);
    if (!n || n > vk.texture_count || vk.textures[n].cube || !vk.textures[n].view || sampled.failed)
        return fallback;
    if (!sampled.pool) {
        VkDescriptorPoolSize pool_size = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                           SAMPLED_SLOTS * (MAX_TEXTURES + 1) };
        VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        VkPhysicalDeviceProperties gpu;

        pool_info.maxSets = SAMPLED_SLOTS * (MAX_TEXTURES + 1);
        pool_info.poolSizeCount = 1;
        pool_info.pPoolSizes = &pool_size;
        if (vkCreateDescriptorPool(vk.device, &pool_info, NULL, &sampled.pool) != VK_SUCCESS) {
            sampled.pool = VK_NULL_HANDLE;
            sampled.failed = 1;
            fprintf(stderr, "[ngl_vk] weapon-p1: the draws' own sampling couldn't be made: every texture as before\n");
            return fallback;
        }
        vkGetPhysicalDeviceProperties(vk.gpu, &gpu);
        sampled.device_most = gpu.limits.maxSamplerAnisotropy;
        fprintf(stderr, "[ngl_vk] weapon-p1: the draws' own sampling is made (anisotropy %s, at most %g)\n",
                vk.anisotropy_feature ? "on" : "not on the device", (double)sampled.device_most);
    }
    /* the game's anisotropy, raised to the player's floor, never lowered; none without smaller levels */
    if (aniso > 4u)
        aniso = 4u;
    if (aniso_step(anisotropy_floor) > aniso)
        aniso = aniso_step(anisotropy_floor);
    if (!addresses.mipped[n] || !vk.anisotropy_feature)
        aniso = 0u;
    addressing = code == NGL_VK_ADDRESS_WRAP ? SAMPLED_REPEAT
                 : code == NGL_VK_ADDRESS_BORDER && border ? SAMPLED_BORDER : SAMPLED_EDGE;
    kind = ((addressing * 2u + ((byte & NGL_VK_SAMPLING_MIP_NEAREST) ? 1u : 0u)) * 2u +
            ((byte & NGL_VK_SAMPLING_NEAREST) ? 1u : 0u)) * SAMPLED_ANISO_STEPS + aniso;
    for (int k = 0; k < SAMPLED_SLOTS && slot < 0; k++) {
        if (sampled.kind[n][k] == kind + 1u)
            slot = k;
    }
    if (slot < 0) {     /* a free slot, else the one bound longest ago, if not by this frame */
        for (int k = 0; k < SAMPLED_SLOTS; k++) {
            if (!sampled.kind[n][k] || sampled.bound[n][k] < frame) {
                if (slot < 0 || !sampled.kind[n][k] || (sampled.kind[n][slot] &&
                                                       sampled.bound[n][k] < sampled.bound[n][slot]))
                    slot = k;
            }
        }
        if (slot < 0) {
            if (!sampled.said_full)
                fprintf(stderr, "[ngl_vk] weapon-p1: texture %u drawn with more than %d filters in one frame: the "
                        "rest as before (said once)\n", n, SAMPLED_SLOTS);
            sampled.said_full = 1;
            return fallback;
        }
        sampled.kind[n][slot] = (uint8_t)(kind + 1u);
        sampled.written[n][slot] = 0;
    }
    if (!sampled.set[n][slot]) {
        set_info.descriptorPool = sampled.pool;
        set_info.descriptorSetCount = 1;
        set_info.pSetLayouts = &vk.set_layout;
        if (vkAllocateDescriptorSets(vk.device, &set_info, &sampled.set[n][slot]) != VK_SUCCESS) {
            sampled.set[n][slot] = VK_NULL_HANDLE;
            sampled.kind[n][slot] = 0;
            return fallback;
        }
    }
    if (!sampled.written[n][slot]) {
        image_info.sampler = sampled_sampler(kind);
        if (!image_info.sampler) {
            sampled.kind[n][slot] = 0;
            return fallback;
        }
        image_info.imageView = vk.textures[n].view;
        image_info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        write.dstSet = sampled.set[n][slot];
        write.dstBinding = 0;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device, 1, &write, 0, NULL);
        sampled.written[n][slot] = 1;
    }
    sampled.bound[n][slot] = frame;
    return sampled.set[n][slot];
}

/* [rexglue-native thread2] 2026-12-01 weapon-p1: see ngl_vk.h */
void ngl_vk_set_anisotropy_floor(float most)
{
    anisotropy_floor = most > 1.0f ? most : 1.0f;
    if (!vk.device)
        anisotropy_floor_asked = 1;
}

float ngl_vk_anisotropy_most(void)
{
    VkPhysicalDeviceProperties gpu;

    if (!vk.device || !vk.anisotropy_feature)
        return 1.0f;
    vkGetPhysicalDeviceProperties(vk.gpu, &gpu);
    return gpu.limits.maxSamplerAnisotropy;
}
