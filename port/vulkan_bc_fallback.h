/* Included by the Vulkan backend (cmake/BuzzVulkanUpload.cmake): without
 * textureCompressionBC a BC texture becomes RGBA8, decoded at upload. */
#include "bc_decode.h"

static u8 buzz_bc_fallback(rsx_be_format fmt)
{
    if (s_vk.bc_ok) return 0;
    return fmt == RSX_BE_FMT_BC1 ? 1 : fmt == RSX_BE_FMT_BC2 ? 2 : fmt == RSX_BE_FMT_BC3 ? 3 : 0;
}

/* Returns the decoded texels, valid until this thread's next call, or NULL. */
static const void* buzz_bc_texels(int kind, u32 w, u32 h, const void* src, u32 row_bytes, u32 rows)
{
    static _Thread_local u32* texels;
    static _Thread_local size_t capacity;
    const size_t need = (size_t)w * h;
    if (need > capacity) {
        u32* grown = (u32*)realloc(texels, need * sizeof *texels);
        if (!grown) return NULL;
        texels = grown; capacity = need;
    }
    bc_decode_image(kind, (const uint8_t*)src, row_bytes, rows, w, h, texels);
    return texels;
}
