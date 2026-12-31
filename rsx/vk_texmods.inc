typedef struct {
    VkImage image;
    VkDeviceMemory memory;
    VkImageView view;
    TexmodsStage stage;
} TexGarbage;

enum { TEX_GARBAGE = 256, TEX_SETTLED_MS = 500 };
static TexGarbage tex_garbage[NFRAME][TEX_GARBAGE];
static int tex_garbage_count[NFRAME];

static void drain_all(void);

static int tex_stage_open(size_t size, TexmodsStage* stage)
{
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    uint8_t* data = NULL;
    if (!make_buf(size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &buffer, &memory, &data)) {
        vkDestroyBuffer(g_dev, buffer, NULL);
        vkFreeMemory(g_dev, memory, NULL);
        return 0;
    }
    *stage = (TexmodsStage){data, (uint64_t)buffer, (uint64_t)memory};
    return 1;
}

static void tex_stage_close(const TexmodsStage* stage)
{
    vkDestroyBuffer(g_dev, (VkBuffer)stage->buffer, NULL);
    vkFreeMemory(g_dev, (VkDeviceMemory)stage->memory, NULL);
}

static void tex_garbage_empty(int slot)
{
    for (int i = 0; i < tex_garbage_count[slot]; i++) {
        const TexGarbage* old = &tex_garbage[slot][i];
        vkDestroyImageView(g_dev, old->view, NULL);
        vkDestroyImage(g_dev, old->image, NULL);
        vkFreeMemory(g_dev, old->memory, NULL);
        tex_stage_close(&old->stage);
    }
    tex_garbage_count[slot] = 0;
}

static void tex_discard(TexGarbage old)
{
    if (tex_garbage_count[g_fslot] == TEX_GARBAGE) {
        drain_all();
        for (int slot = 0; slot < NFRAME; slot++) tex_garbage_empty(slot);
        dset_cache_drop();
    }
    tex_garbage[g_fslot][tex_garbage_count[g_fslot]++] = old;
}

static void tex_unload(Tex* x)
{
    tex_unlink(x);
    tex_discard((TexGarbage){x->img, x->mem, x->view});
    memset(x, 0, sizeof *x);
}

static TexmodsGuest tex_guest(const Tex* x)
{
    uint32_t width = x->rect >> 16, height = x->rect & 0xffff;
    return (TexmodsGuest){x->fmt >> 8 & 0xff, width, height, tex_levels(x->fmt, width, height, 1), x->ctl3 & 0xfffff};
}

static int tex_replaceable(const Tex* x)
{
    uint32_t format = GCM_TEX_FMT(x->fmt >> 8 & 0xff);
    return x->ready && x->type == FP_TEX_2D && (format < 0x90 || format > 0x93);
}

static size_t tex_guest_bytes(const Tex* x, const TexmodsGuest* guest, uint32_t levels)
{
    size_t bytes = tex_total_bytes(guest->format, guest->width, guest->height, 1, levels, 0, guest->pitch);
    return x->ea + bytes <= g_mem_size ? bytes : 0;
}

static uint64_t tex_content(const Tex* x)
{
    TexmodsGuest guest = tex_guest(x);
    return tex_guest_bytes(x, &guest, 1) ? texmods_hash(g_base + x->ea, &guest) : 0;
}

static void tex_image_barrier(VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to, VkAccessFlags before,
                              VkAccessFlags after)
{
    VkImageMemoryBarrier barrier = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = before,
        .dstAccessMask = after, .oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = image,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1}};
    vkCmdPipelineBarrier(g_cmd, stages_for(before, 1), stages_for(after, 0), 0, 0, NULL, 0, NULL, 1, &barrier);
}

static VkComponentMapping tex_channels(uint32_t guest_format, TexmodsFormat format)
{
    enum { R = VK_COMPONENT_SWIZZLE_R, G = VK_COMPONENT_SWIZZLE_G, ONE = VK_COMPONENT_SWIZZLE_ONE };
    if (GCM_TEX_FMT(guest_format) == 0x81) return (VkComponentMapping){R, R, R, R};
    if (GCM_TEX_FMT(guest_format) == 0x8b) return (VkComponentMapping){R, G, R, G};
    if (format == TEXMODS_R8 || format == TEXMODS_BC4) return (VkComponentMapping){R, R, R, ONE};
    return (VkComponentMapping){0};
}

static void tex_replace(Tex* x, const TexmodsImage* art)
{
    static const VkFormat formats[] = {
        [TEXMODS_BC1] = VK_FORMAT_BC1_RGBA_UNORM_BLOCK, [TEXMODS_BC2] = VK_FORMAT_BC2_UNORM_BLOCK,
        [TEXMODS_BC3] = VK_FORMAT_BC3_UNORM_BLOCK, [TEXMODS_BC4] = VK_FORMAT_BC4_UNORM_BLOCK,
        [TEXMODS_BC5] = VK_FORMAT_BC5_UNORM_BLOCK, [TEXMODS_BC7] = VK_FORMAT_BC7_UNORM_BLOCK,
        [TEXMODS_BGRA8] = VK_FORMAT_B8G8R8A8_UNORM, [TEXMODS_R8] = VK_FORMAT_R8_UNORM};
    TexGarbage made = {0};
    x->waiting = 0;
    if (!make_img_tex(art->width, art->height, 1, art->levels, FP_TEX_2D, formats[art->format],
                      tex_channels(x->fmt >> 8 & 0xff, art->format), &made.image, &made.memory, &made.view)) {
        vkDestroyImageView(g_dev, made.view, NULL);
        vkDestroyImage(g_dev, made.image, NULL);
        vkFreeMemory(g_dev, made.memory, NULL);
        fprintf(stderr, "[TEXMODS] no video memory for %016llX (%ux%u)\n", (unsigned long long)art->hash, art->width,
                art->height);
        return;
    }
    rp_end();
    cmd_begin();
    tex_image_barrier(made.image, art->levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                      VK_ACCESS_TRANSFER_WRITE_BIT);
    VkBufferImageCopy regions[TEXMODS_LEVELS];
    for (uint32_t i = 0; i < art->levels; i++) {
        uint32_t width = art->width >> i, height = art->height >> i;
        regions[i] = (VkBufferImageCopy){.bufferOffset = art->offsets[i],
            .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, i, 0, 1},
            .imageExtent = {width ? width : 1, height ? height : 1, 1}};
    }
    vkCmdCopyBufferToImage(g_cmd, (VkBuffer)art->stage.buffer, made.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           art->levels, regions);
    tex_image_barrier(made.image, art->levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
    tex_discard((TexGarbage){x->img, x->mem, x->view});
    VkMemoryRequirements needs;
    vkGetImageMemoryRequirements(g_dev, made.image, &needs);
    x->img = made.image;
    x->mem = made.memory;
    x->view = made.view;
    x->bytes = needs.size;
    x->nmip = art->levels;
    x->art_w = art->width;
    x->art_h = art->height;
    TexmodsGuest guest = tex_guest(x);
    float ratio = (float)(art->width > art->height ? art->width : art->height) /
                  (float)(guest.width > guest.height ? guest.width : guest.height);
    x->finer = (int8_t)fminf(fmaxf(roundf(log2f(ratio)), -7), 7);
    x->game_levels = (uint8_t)guest.levels;
    x->replaced = 1;
    x->single = art->format == TEXMODS_R8 || art->format == TEXMODS_BC4;
}

static void tex_loaded(Tex* x)
{
    TexmodsImage art;
    x->content = 0;
    x->since = GetTickCount64();
    x->dumped = x->waiting = 0;
    if ((!texmods_count() && !texmods_dumping()) || !tex_replaceable(x)) return;
    x->content = tex_content(x);
    if (!texmods_find(x->content)) return;
    x->waiting = 1;
    if (!texmods_fetch(x->content, &art)) return;
    tex_replace(x, &art);
    tex_discard((TexGarbage){.stage = art.stage});
}

static void tex_refresh_mods(void)
{
    drain_all();
    for (int i = 0; i < NTEX; i++) {
        Tex* x = &g_tex[i];
        if (!tex_replaceable(x)) continue;
        if (!x->content && texmods_count()) x->content = tex_content(x);
        if (x->replaced || texmods_find(x->content)) tex_free(x);
    }
    dset_cache_drop();
}

static void tex_install_ready(void)
{
    const size_t enough = 48u << 20;
    TexmodsImage art;
    for (size_t bytes = 0; bytes < enough && texmods_take(&art); bytes += art.size) {
        for (int i = 0; i < NTEX; i++)
            if (g_tex[i].waiting && g_tex[i].content == art.hash) tex_replace(&g_tex[i], &art);
        tex_discard((TexGarbage){.stage = art.stage});
    }
}

static int tex_dump(const Tex* x)
{
    TexmodsGuest guest = tex_guest(x);
    size_t bytes = tex_guest_bytes(x, &guest, guest.levels);
    return bytes && texmods_dump(x->content, &guest, g_base + x->ea, bytes);
}

static void tex_dump_settled(void)
{
    const size_t enough = 16u << 20;
    ULONGLONG now = GetTickCount64();
    size_t bytes = 0;
    for (int i = 0; i < NTEX && bytes < enough; i++) {
        Tex* x = &g_tex[i];
        if (x->dumped || !tex_replaceable(x) || now - x->since < TEX_SETTLED_MS) continue;
        if (!x->content && x->last_frame + 1 < g_frame) continue;
        TexmodsGuest guest = tex_guest(x);
        size_t size = tex_guest_bytes(x, &guest, guest.levels);
        uint64_t content = size ? tex_content(x) : 0;
        bytes += size;
        if (!x->content) x->content = content;
        x->dumped = !content || content != x->content || texmods_dumped(content) || tex_dump(x);
    }
}

static void tex_dump_asked(uint64_t hash)
{
    int saved = texmods_dumped(hash);
    for (int i = 0; i < NTEX && !saved; i++) {
        Tex* x = &g_tex[i];
        if (x->content == hash && tex_replaceable(x) && tex_content(x) == hash) saved = tex_dump(x);
    }
    texmods_answer_dump(hash, saved);
}

static int compare_sizes(const void* a, const void* b)
{
    const Tex *x = *(Tex* const*)a, *y = *(Tex* const*)b;
    uint32_t first = (x->rect >> 16) * (x->rect & 0xffff), second = (y->rect >> 16) * (y->rect & 0xffff);
    if (first != second) return first > second ? -1 : 1;
    return x->content < y->content ? -1 : x->content > y->content;
}

static void tex_browse(void)
{
    enum { CELL = 128, ACROSS = 16, BATCH = ACROSS * ACROSS, SIDE = CELL * ACROSS };
    static Tex* seen[NTEX];
    int found = 0, count = 0;
    for (int i = 0; i < NTEX; i++) {
        Tex* x = &g_tex[i];
        if (!tex_replaceable(x) || x->last_frame + 1 < g_frame) continue;
        if (!x->content) x->content = tex_content(x);
        if (x->content) seen[found++] = x;
    }
    qsort(seen, found, sizeof *seen, compare_sizes);
    for (int i = 0; i < found; i++)
        if (!count || seen[count - 1]->content != seen[i]->content) seen[count++] = seen[i];
    TexmodsView* views = calloc(count ? count : 1, sizeof *views);
    uint32_t* thumbs = calloc(count ? count : 1, CELL * CELL * sizeof *thumbs);
    VkImage sheet = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    uint8_t* data = NULL;
    int ready = views && thumbs &&
        make_img(SIDE, SIDE, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                 VK_IMAGE_ASPECT_COLOR_BIT, &sheet, &memory[0], NULL) &&
        make_buf_ex(SIDE * SIDE * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT, &buffer,
                    &memory[1], &data);
    for (int first = 0; ready && first < count; first += BATCH) {
        int last = first + BATCH < count ? first + BATCH : count;
        rp_end();
        cmd_begin();
        tex_image_barrier(sheet, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                          VK_ACCESS_TRANSFER_WRITE_BIT);
        for (int i = first; i < last; i++) {
            const Tex* x = seen[i];
            TexmodsView* view = &views[i];
            view->hash = x->content;
            view->guest = tex_guest(x);
            view->replaced = x->replaced;
            view->dumped = texmods_dumped(x->content);
            uint32_t width = view->guest.width, height = view->guest.height, longest = width > height ? width : height;
            view->thumb_width = width * CELL / longest ? width * CELL / longest : 1;
            view->thumb_height = height * CELL / longest ? height * CELL / longest : 1;
            view->thumb = thumbs + (size_t)i * CELL * CELL;
            uint32_t full_width = x->replaced ? x->art_w : width, full_height = x->replaced ? x->art_h : height;
            uint32_t level = 0;
            while (level + 1 < x->nmip && (full_width > full_height ? full_width : full_height) >> level >= 2 * CELL) level++;
            int32_t from_width = full_width >> level ? full_width >> level : 1;
            int32_t from_height = full_height >> level ? full_height >> level : 1;
            int32_t left = (i - first) % ACROSS * CELL, top = (i - first) / ACROSS * CELL;
            VkImageBlit blit = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1},
                .srcOffsets = {{0, 0, 0}, {from_width, from_height, 1}},
                .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .dstOffsets = {{left, top, 0}, {left + (int32_t)view->thumb_width, top + (int32_t)view->thumb_height, 1}}};
            tex_image_barrier(x->img, x->nmip, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                              VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_SHADER_READ_BIT, VK_ACCESS_TRANSFER_READ_BIT);
            vkCmdBlitImage(g_cmd, x->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, sheet,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            tex_image_barrier(x->img, x->nmip, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                              VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
        }
        tex_image_barrier(sheet, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                          VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
        VkBufferImageCopy region = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
            .imageExtent = {SIDE, SIDE, 1}};
        vkCmdCopyImageToBuffer(g_cmd, sheet, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
        cmd_submit();
        for (int i = first; i < last; i++) {
            const uint32_t* from = (const uint32_t*)data + (size_t)((i - first) / ACROSS) * CELL * SIDE +
                                   (i - first) % ACROSS * CELL;
            uint32_t* to = thumbs + (size_t)i * CELL * CELL;
            for (uint32_t y = 0; y < CELL; y++, from += SIDE, to += CELL) {
                memcpy(to, from, CELL * sizeof *to);
                for (uint32_t c = 0; seen[i]->single && c < CELL; c++) to[c] = 0xff000000 | (to[c] >> 16 & 255) * 0x10101;
            }
        }
    }
    vkDestroyImage(g_dev, sheet, NULL);
    vkDestroyBuffer(g_dev, buffer, NULL);
    for (int i = 0; i < 2; i++) vkFreeMemory(g_dev, memory[i], NULL);
    texmods_show(views, ready ? count : 0, thumbs);
}

static void tex_mods_start(void)
{
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(g_phys, &properties);
    texmods_start(&(TexmodsHost){tex_stage_open, tex_stage_close, properties.limits.maxImageDimension2D,
                                 rsxvk_have_bc()});
}

static void tex_mods_frame(void)
{
    static int dumping;
    if (g_up <= 0) return;
    if (texmods_update()) tex_refresh_mods();
    tex_install_ready();
    if (texmods_dumping() && !dumping)
        for (int i = 0; i < NTEX; i++) g_tex[i].dumped = 0;
    dumping = texmods_dumping();
    if (dumping) tex_dump_settled();
    uint64_t asked = texmods_asked_dump();
    if (asked) tex_dump_asked(asked);
    if (texmods_browse_wanted()) tex_browse();
    cmd_flush();
}
