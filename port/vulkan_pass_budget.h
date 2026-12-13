#pragma once
/* Arm Mali (seen on Mali-G78, driver r38p0): once one render pass has drawn
 * more than about 170 KB of vertices, triangles of the pass's first draw come
 * out misplaced or missing, as if a later draw's vertices had replaced theirs.
 * The data in our buffers is right: ending the pass anywhere in between gives
 * the correct image, while buffer alignment, index binding and vertexOffset
 * make no difference. So merged passes stay well below that size on Mali.
 * Other GPUs keep unlimited passes. */
#define BUZZ_MALI_VENDOR 0x13B5u
#define BUZZ_MALI_PASS_VERTICES 2048u
#define BUZZ_MALI_PASS_BYTES (128u * 1024u)

static struct { u32 vertices; VkDeviceSize bytes; } buzz_pass_used;

static int buzz_pass_limited(void)
{
    static int limited = -1;
    if (limited < 0) {
        VkPhysicalDeviceProperties p;
        pvkGetPhysicalDeviceProperties(s_vk.phys, &p);
        limited = p.vendorID == BUZZ_MALI_VENDOR;
        if (limited) VK_LOG("Mali: render passes limited to %u vertices\n", BUZZ_MALI_PASS_VERTICES);
    }
    return limited;
}

/* Whether the draw may join the open pass. */
static int buzz_pass_has_room(u32 vertices, VkDeviceSize bytes)
{
    return !buzz_pass_limited() ||
        (buzz_pass_used.vertices + vertices <= BUZZ_MALI_PASS_VERTICES &&
         buzz_pass_used.bytes + bytes <= BUZZ_MALI_PASS_BYTES);
}

static void buzz_pass_add(int joined, u32 vertices, VkDeviceSize bytes)
{
    if (!joined) buzz_pass_used.vertices = 0, buzz_pass_used.bytes = 0;
    buzz_pass_used.vertices += vertices;
    buzz_pass_used.bytes += bytes;
}
