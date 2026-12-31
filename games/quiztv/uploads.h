/* Included in the Windows Vulkan backend after vk_batch_clear_begin.
 * Each command context owns a coherent upload arena. Reset its cursor only
 * after the SDK retires the previous submission and starts a new recording.
 * A synchronous flush also completes before the next recording begins. */
enum { TV_UPLOAD_BYTES = 4 * 1024 * 1024 };

static int tv_queue_upload(VkImage img, u32 layer, u32 mip, u32 x, u32 y, u32 z,
                           u32 w, u32 h, size_t tight, u32 rows,
                           const void* src, u32 row_bytes)
{
    if (!tv_transfers || !s_batch.async_ready || !tight || !rows ||
        tight > TV_UPLOAD_BYTES / rows || tight > row_bytes) return 0;
    const unsigned i = s_batch.active_context;
    vk_buffer* arena = &tv_staging[i];
    const size_t size = tight * rows;
    const size_t offset = s_batch.recording ? (tv_head[i] + 255u) & ~(size_t)255 : 0;
    if (size > TV_UPLOAD_BYTES - offset) return 0;
    const u64 start = vk_perf_now();
    if (!arena->buf) {
        if (vk_create_host_buffer(arena, TV_UPLOAD_BYTES, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)
            || !arena->coherent) {
            vk_destroy_buffer(arena);
            tv_transfers = 0;
            return 0;
        }
    }
    const int queued = vk_batch_clear_begin();
    if (queued <= 0) return queued;
    tv_head[i] = offset + size;
    vk_perf_add(&s_perf.upload_staging_ns, start);
    const u64 copy = vk_perf_now();
    u8* dst = (u8*)arena->ptr + offset;
    if (tight == row_bytes) memcpy(dst, src, size);
    else for (u32 row = 0; row < rows; ++row)
        memcpy(dst + row * tight, (const u8*)src + (size_t)row * row_bytes, tight);
    vk_perf_add(&s_perf.upload_copy_ns, copy);

    vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    VkBufferImageCopy region = {
        .bufferOffset = offset,
        .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, mip, layer, 1 },
        .imageOffset = { (int32_t)x, (int32_t)y, (int32_t)z },
        .imageExtent = { w, h, 1 },
    };
    pvkCmdCopyBufferToImage(s_vk.cmd, arena->buf, img, VK_IMAGE_LAYOUT_GENERAL, 1, &region);
    vk_barrier_image(img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL);
    if (s_perf.on) {
        __atomic_fetch_add(&s_perf.upload_calls, 1, __ATOMIC_RELAXED);
        __atomic_fetch_add(&s_perf.upload_bytes, size, __ATOMIC_RELAXED);
        if (!(++tv_queued_uploads % 1024))
            VK_LOG("Quiz TV queued uploads=%llu snapshots=%llu\n",
                   (unsigned long long)tv_queued_uploads, (unsigned long long)tv_queued_snapshots);
    }
    if (++s_batch.clear_commands >= s_batch.limit && vk_batch_flush_as(8)) return -1;
    return 1;
}
