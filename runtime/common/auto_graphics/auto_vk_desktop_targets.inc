/* auto_vk_desktop_targets.inc -- included by the Linux and Windows Vulkan renderers
 * before their target functions. A full-size target may be drawn at another size
 * than the guest thinks it has (guest_w, guest_h): the height the automatic graphics
 * chose. Images here live in GENERAL; the Android renderer, which tracks layouts, has
 * the same in its own file. */
static u32 s_auto_height;              /* what the targets have now; 0 = not automatic */
static int vk_auto_dims(u32* w, u32* h)
{
    if (!s_auto_height && !(s_auto_height = (u32)auto_gfx_height())) return 0;
    if (*w >= 1280u && *h != s_auto_height) {
        const u32 nw = (*w * s_auto_height + *h / 2u) / *h;
        if (nw <= vk_max_dim() && s_auto_height <= vk_max_dim()) { *w = nw; *h = s_auto_height; }
    }
    return 1;
}
static int vk_eng_scaled(const vk_eng_obj* o)
{
    return o->guest_w && (o->guest_w != o->w || o->guest_h != o->h);
}
static float vk_eng_scale_x(const vk_eng_obj* o) { return vk_eng_scaled(o) ? (float)o->w / (float)o->guest_w : 1.0f; }
static float vk_eng_scale_y(const vk_eng_obj* o) { return vk_eng_scaled(o) ? (float)o->h / (float)o->guest_h : 1.0f; }

/* What the guest reads or writes goes through an image of its own size. */
static struct { vk_image im; VkFormat fmt; u32 w, h; } s_gsize[2];     /* colour, depth */
static int vk_can_blit(VkFormat f)
{
    VkFormatProperties fp;
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
    pvkGetPhysicalDeviceFormatProperties(s_vk.phys, f, &fp);
    return (fp.optimalTilingFeatures & need) == need;
}
static VkImage vk_eng_guest_image(const vk_eng_obj* o)
{
    const int d = o->kind == VK_ENG_DEPTH;
    if (s_gsize[d].im.img && s_gsize[d].fmt == o->fmt && s_gsize[d].w == o->guest_w && s_gsize[d].h == o->guest_h)
        return s_gsize[d].im.img;
    if (s_gsize[d].im.img) { vk_slots_wait_all(); vk_destroy_image(&s_gsize[d].im); }
    if (!vk_can_blit(o->fmt) ||
        vk_create_image(&s_gsize[d].im, o->fmt, o->guest_w, o->guest_h,
                        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                        d ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT)) {
        static int said;
        if (!said++) VK_LOG("engine: this GPU cannot resize format %d; the guest cannot read or write that target\n", (int)o->fmt);
        vk_destroy_image(&s_gsize[d].im);
        return VK_NULL_HANDLE;
    }
    s_gsize[d].fmt = o->fmt; s_gsize[d].w = o->guest_w; s_gsize[d].h = o->guest_h;
    return s_gsize[d].im.img;
}
static void vk_eng_guest_images_release(void)
{
    for (int i = 0; i < 2; i++) { vk_destroy_image(&s_gsize[i].im); s_gsize[i].w = 0; }
}
/* Copy between a target and `rows`, both in guest pixels. Waits for the GPU. */
static int vk_eng_scaled_copy(vk_eng_obj* o, u32 x, u32 y, u32 w, u32 h, u8* rows, u32 row_bytes, int write)
{
    const int depth = o->kind == VK_ENG_DEPTH;
    const VkImageAspectFlags part = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageAspectFlags all = depth ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout at = VK_IMAGE_LAYOUT_GENERAL;
    const size_t tight = (size_t)w * (depth ? 4u : o->bpp);
    if (!w || !h || x + w > o->guest_w || y + h > o->guest_h) return -1;
    if (depth) vk_ms_depth_out(o);
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    const VkImage g = vk_eng_guest_image(o);
    vk_buffer* const st = g ? vk_stage_get(write ? &s_up_stage : &s_rb_stage, (VkDeviceSize)tight * h,
                                           write ? VK_BUFFER_USAGE_TRANSFER_SRC_BIT : VK_BUFFER_USAGE_TRANSFER_DST_BIT) : NULL;
    if (!st || (write && !st->coherent)) return -1;
    if (write) for (u32 r = 0; r < h; r++) memcpy((u8*)st->ptr + r * tight, rows + (size_t)r * row_bytes, tight);
    if (vk_begin()) return -1;
    VkBufferImageCopy c = { .imageSubresource = { part, 0, 0, 1 }, .imageOffset = { (int32_t)x, (int32_t)y, 0 }, .imageExtent = { w, h, 1 } };
    /* The rectangle, on the guest's grid and on the target's. */
    const VkOffset3D ga = { (int32_t)x, (int32_t)y, 0 }, gb = { (int32_t)(x + w), (int32_t)(y + h), 1 };
    const VkOffset3D ta = { (int32_t)((u64)x * o->w / o->guest_w), (int32_t)((u64)y * o->h / o->guest_h), 0 };
    const VkOffset3D tb = { (int32_t)(((u64)(x + w) * o->w + o->guest_w - 1u) / o->guest_w),
                            (int32_t)(((u64)(y + h) * o->h + o->guest_h - 1u) / o->guest_h), 1 };
    VkImageBlit b = { .srcSubresource = { part, 0, 0, 1 }, .dstSubresource = { part, 0, 0, 1 } };
    const VkFilter f = depth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    vk_barrier_image(g, all, VK_IMAGE_LAYOUT_UNDEFINED);
    vk_barrier_image(o->im.img, all, at);
    if (write) {
        pvkCmdCopyBufferToImage(s_vk.cmd, st->buf, g, at, 1, &c);
        vk_barrier_image(g, all, at);
        b.srcOffsets[0] = ga; b.srcOffsets[1] = gb; b.dstOffsets[0] = ta; b.dstOffsets[1] = tb;
        pvkCmdBlitImage(s_vk.cmd, g, at, o->im.img, at, 1, &b, f);
        vk_barrier_image(o->im.img, all, at);
        if (o->msaa.img) o->ms_stale = 1;
        return vk_submit_and_wait() ? -1 : 0;
    }
    b.srcOffsets[0] = ta; b.srcOffsets[1] = tb; b.dstOffsets[0] = ga; b.dstOffsets[1] = gb;
    pvkCmdBlitImage(s_vk.cmd, o->im.img, at, g, at, 1, &b, f);
    vk_barrier_image(g, all, at);
    pvkCmdCopyImageToBuffer(s_vk.cmd, g, at, st->buf, 1, &c);
    VkBufferMemoryBarrier hb = { .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
                                 .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
                                 .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                                 .buffer = st->buf, .offset = 0, .size = VK_WHOLE_SIZE };
    pvkCmdPipelineBarrier(s_vk.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &hb, 0, NULL);
    if (vk_submit_and_wait()) return -1;
    vk_invalidate(st);
    for (u32 r = 0; r < h; r++) memcpy(rows + (size_t)r * row_bytes, (const u8*)st->ptr + r * tight, tight);
    return 0;
}

/* The multisampled half of a target. */
static int vk_auto_samples(const vk_eng_obj* o, u32 w, u32 h, vk_image* ms)
{
    const int depth = o->kind == VK_ENG_DEPTH;
    if (vk_create_image_samples(ms, o->fmt, w, h, 1, s_vk.msaa_samples,
                                depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                                      : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                        VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                                depth ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT)) return -1;
    return 0;
}
static int vk_auto_resize(u32 hd)
{
    vk_eng_obj* o = &s_eobj[hd];
    const int depth = o->kind == VK_ENG_DEPTH;
    const VkImageAspectFlags all = depth ? s_vk.depth_aspect : VK_IMAGE_ASPECT_COLOR_BIT;
    const VkImageLayout at = VK_IMAGE_LAYOUT_GENERAL;
    u32 w = o->guest_w, h = o->guest_h;
    vk_image im = { 0 }, ms = { 0 };
    VkFramebuffer fb = VK_NULL_HANDLE;
    if (!vk_auto_dims(&w, &h) || (w == o->w && h == o->h)) return 0;
    int bad = vk_create_image(&im, o->fmt, w, h,
                              (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT) |
                              (!depth || o->msaa.img ? VK_IMAGE_USAGE_SAMPLED_BIT : 0u) |
                              VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, all);
    if (!bad && o->msaa.img) {
        bad = vk_auto_samples(o, w, h, &ms);
        VkImageView views[2] = { ms.view, im.view };
        VkFramebufferCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                       .renderPass = depth ? vk_eng_clear_depth_rp(1, 1) : vk_eng_clear_color_rp(o->fmt),
                                       .attachmentCount = depth ? 1u : 2u, .pAttachments = views,
                                       .width = w, .height = h, .layers = 1 };
        bad = bad || !fi.renderPass || pvkCreateFramebuffer(s_vk.device, &fi, NULL, &fb) != VK_SUCCESS;
    }
    if (bad || vk_begin()) {
        VK_LOG("automatic resolution: no memory for a %ux%u target; it keeps %ux%u\n", w, h, o->w, o->h);
        if (fb) pvkDestroyFramebuffer(s_vk.device, fb, NULL);
        vk_destroy_image(&im); vk_destroy_image(&ms);
        return 0;
    }
    vk_barrier_image(im.img, all, VK_IMAGE_LAYOUT_UNDEFINED);
    vk_barrier_image(o->im.img, all, at);
    if (vk_can_blit(o->fmt)) {
        VkImageBlit b = { .srcSubresource = { all, 0, 0, 1 }, .dstSubresource = { all, 0, 0, 1 },
                          .srcOffsets = { { 0, 0, 0 }, { (int32_t)o->w, (int32_t)o->h, 1 } },
                          .dstOffsets = { { 0, 0, 0 }, { (int32_t)w, (int32_t)h, 1 } } };
        pvkCmdBlitImage(s_vk.cmd, o->im.img, at, im.img, at, 1, &b, depth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    } else {                            /* as a new target */
        const VkImageSubresourceRange r = { all, 0, 1, 0, 1 };
        const VkClearColorValue zero = { .float32 = { 0.0f, 0.0f, 0.0f, 0.0f } };
        const VkClearDepthStencilValue far_plane = { 1.0f, 0 };
        if (depth) pvkCmdClearDepthStencilImage(s_vk.cmd, im.img, at, &far_plane, 1, &r);
        else pvkCmdClearColorImage(s_vk.cmd, im.img, at, &zero, 1, &r);
    }
    vk_barrier_image(im.img, all, at);
    if (ms.img) vk_barrier_image(ms.img, all, VK_IMAGE_LAYOUT_UNDEFINED);
    vk_submit_and_wait();
    vk_ms_release(o);
    if (o->clear_fb) pvkDestroyFramebuffer(s_vk.device, o->clear_fb, NULL);
    vk_destroy_image(&o->msaa);
    vk_destroy_image(&o->im);
    o->im = im; o->msaa = ms; o->clear_fb = fb; o->w = w; o->h = h;
    o->ms_stale = ms.img != VK_NULL_HANDLE; o->im_stale = 0;
    for (u32 i = 1; !depth && i < VK_ENG_MAX_OBJ; i++) {
        vk_eng_obj* v = &s_eobj[i];
        if (v->kind != VK_ENG_VIEW || v->surface != hd) continue;
        VkImageView view = VK_NULL_HANDLE;
        if (vk_eng_make_view(im.img, v->fmt, 1, vk_remap(v->remap, v->rsx_fmt), 0, &view)) continue;
        pvkDestroyImageView(s_vk.device, v->im.view, NULL);
        v->im.view = view; v->w = w; v->h = h;
    }
    return 1;
}

/* The automatic graphics chose another height: give every full-size target its new
 * size, keeping what is in it. Between frames, with the GPU idle. */
static void vk_eng_snapshot_pool_drain(void);
static void vk_auto_frame(void)
{
    const u32 want = (u32)auto_gfx_height(), was = s_auto_height;
    if (!want || want == was) return;
    const double t0 = vk_now_seconds();
    u32 n = 0;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++)
        if (s_eobj[i].kind == VK_ENG_DEPTH && s_eobj[i].im_stale) vk_ms_depth_out(&s_eobj[i]);
    if (s_eb_pending) vk_eng_flush();
    vk_slots_wait_all();
    vk_eng_drop_framebuffers();
    vk_eng_snapshot_pool_drain();
    s_auto_height = want;
    for (u32 i = 1; i < VK_ENG_MAX_OBJ; i++) {
        const int target = (s_eobj[i].kind == VK_ENG_COLOR && !s_eobj[i].snapshot) || s_eobj[i].kind == VK_ENG_DEPTH;
        if (target && s_eobj[i].resizable) n += (u32)vk_auto_resize(i);
    }
    VK_LOG("automatic resolution: height %u -> %u, %u targets, %.1f ms\n", was, want, n, (vk_now_seconds() - t0) * 1e3);
}
