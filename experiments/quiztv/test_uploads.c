/* Compile with clang-cl /std:c17 /I<path to Vulkan headers> test_uploads.c.
 * No driver needed. Verify packing and ownership across recording contexts. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <vulkan/vulkan_core.h>

typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef struct { VkBuffer buf; int coherent; void *ptr; } vk_buffer;
static vk_buffer tv_staging[4];
static size_t tv_head[4];
static int tv_transfers = 1;
static struct { int async_ready, recording; u32 active_context, clear_commands, limit; } s_batch;
static struct { int on; u64 upload_calls, upload_bytes; } s_perf;
static struct { VkCommandBuffer cmd; } s_vk;
static u64 tv_queued_uploads;
static int barriers, copies;
static size_t destination;
static u8 backing[2][4 * 1024 * 1024];

#define vk_perf_now() 0
#define vk_perf_add(field, start) ((void)(start))
#define VK_LOG(...) ((void)0)

static int vk_create_host_buffer(vk_buffer* b, size_t size, VkBufferUsageFlags usage)
{
    assert(size == sizeof(backing[0]) && usage == VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    b->ptr = backing[s_batch.active_context];
    b->buf = (VkBuffer)b->ptr;
    b->coherent = 1;
    return 0;
}
static void vk_destroy_buffer(vk_buffer* b) { assert(0); }
static int vk_batch_clear_begin(void) { s_batch.recording = 1; return 1; }
static int vk_batch_flush_as(int reason) { assert(0); return -1; }
static void vk_barrier_image(VkImage image, VkImageAspectFlags aspect, VkImageLayout layout)
{
    assert(aspect == VK_IMAGE_ASPECT_COLOR_BIT && layout == VK_IMAGE_LAYOUT_GENERAL);
    ++barriers;
}
static void pvkCmdCopyBufferToImage(VkCommandBuffer cmd, VkBuffer buf, VkImage img,
                                    VkImageLayout layout, u32 count, const VkBufferImageCopy* region)
{
    assert(barriers == 2 * copies + 1);
    assert(count == 1 && region->bufferOffset == destination);
    assert(buf == tv_staging[s_batch.active_context].buf);
    ++copies;
}
#include "uploads.h"

static int upload(const u8* src, size_t tight, u32 pitch)
{
    return tv_queue_upload(VK_NULL_HANDLE, 0, 0, 0, 0, 0, 1, 2, tight, 2, src, pitch);
}

int main(void)
{
    const u8 rows[] = {1,2,3,4,0,0,5,6,7,8,0,0};
    const u8 packed[] = {1,2,3,4,5,6,7,8};
    s_batch.limit = 512;
    assert(!upload(rows, 4, 6));
    s_batch.async_ready = 1;
    assert(upload(rows, 4, 6) == 1);
    destination = 256;
    assert(upload(packed, 4, 4) == 1);
    assert(!memcmp(backing[0], packed, 8) && !memcmp(backing[0]+256, packed, 8));
    tv_head[0] = TV_UPLOAD_BYTES-1;
    assert(!upload(rows, 4, 6));
    assert(!upload(rows, SIZE_MAX, 6));
    assert(!upload(rows, 4, 3));
    s_batch.active_context = 1;
    s_batch.recording = 0;
    destination = 0;
    assert(upload(rows, 4, 6) == 1 && !memcmp(backing[1], packed, 8));
    assert(tv_head[0] == TV_UPLOAD_BYTES-1 && tv_head[1] == 8);
    assert(barriers == 6 && copies == 3);
}
