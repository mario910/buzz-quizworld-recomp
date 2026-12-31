/* No display, loader or GPU required. Run from a private test directory. */
#ifdef NDEBUG
#undef NDEBUG
#endif
#ifdef _WIN32
#include <windows.h>
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vulkan/vulkan_core.h>
#define VK_LOG(...) fprintf(stderr, __VA_ARGS__)
static struct { VkDevice device; VkPhysicalDevice phys; } s_vk;
static VkPhysicalDeviceProperties gpu;
static uint64_t ps3_ft_now(void) { static uint64_t t; return ++t; }
static void pvkGetPhysicalDeviceProperties(VkPhysicalDevice device, VkPhysicalDeviceProperties* out)
{
    (void)device;
    *out = gpu;
}
static struct { VkPipelineCacheHeaderVersionOne h; uint32_t payload; } blob;
static int loads, creates, destroys, reject, incomplete;
static VkPipelineCache token;

static VKAPI_ATTR VkResult VKAPI_CALL create_cache(VkDevice d, const VkPipelineCacheCreateInfo* info,
                                                   const VkAllocationCallbacks* a, VkPipelineCache* handle)
{
    (void)d; (void)a;
    ++creates;
    if (info->initialDataSize) {
        ++loads;
        assert(info->initialDataSize == sizeof blob);
        assert(!memcmp(info->pInitialData, &blob, sizeof blob));
    } else assert(!info->pInitialData);
    if (reject) { --reject; return VK_ERROR_OUT_OF_HOST_MEMORY; }
    *handle = token;
    return VK_SUCCESS;
}
static VKAPI_ATTR VkResult VKAPI_CALL get_data(VkDevice d, VkPipelineCache cache, size_t* n, void* out)
{
    (void)d;
    assert(cache == token);
    if (out) {
        if (incomplete) return VK_INCOMPLETE;
        assert(*n >= sizeof blob);
        memcpy(out, &blob, sizeof blob);
    }
    *n = sizeof blob;
    return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL destroy_cache(VkDevice d, VkPipelineCache cache, const VkAllocationCallbacks* a)
{
    (void)d; (void)a;
    assert(cache == token);
    ++destroys;
}
static PFN_vkVoidFunction pvkGetDeviceProcAddr(VkDevice d, const char* name)
{
    (void)d;
    if (!strcmp(name, "vkCreatePipelineCache")) return (PFN_vkVoidFunction)create_cache;
    if (!strcmp(name, "vkGetPipelineCacheData")) return (PFN_vkVoidFunction)get_data;
    if (!strcmp(name, "vkDestroyPipelineCache")) return (PFN_vkVoidFunction)destroy_cache;
    return NULL;
}
static VkResult pvkCreateGraphicsPipelines(VkDevice d, VkPipelineCache cache, uint32_t count,
        const VkGraphicsPipelineCreateInfo* info, const VkAllocationCallbacks* a, VkPipeline* pipeline)
{
    (void)d; (void)info; (void)a; (void)pipeline;
    assert(count == 1 && cache == token);
    return VK_SUCCESS;
}
#include "../port/vulkan_pipeline_cache.h"

int main(void)
{
    gpu.vendorID = 0x13b5;
    gpu.deviceID = 123;
    gpu.driverVersion = 456;
    gpu.pipelineCacheUUID[0] = 73;
    blob.h.headerSize = sizeof blob.h;
    blob.h.headerVersion = VK_PIPELINE_CACHE_HEADER_VERSION_ONE;
    blob.h.vendorID = gpu.vendorID;
    blob.h.deviceID = gpu.deviceID;
    blob.h.pipelineCacheUUID[0] = 73;
    blob.payload = 123;
    token = (VkPipelineCache)(uintptr_t)&blob;
    buzz_cache_init();
    assert(buzz_cache.handle && !loads);
    for (int i = 0; i < 32; ++i) {
        buzz_pipeline_begin();
        assert(buzz_loading == i+1);
        assert(buzz_graphics_pipeline(NULL, NULL) == VK_SUCCESS);
    }
    /* A long intro can reach the pipeline threshold before the studio. */
    for (int i = 0; i < 40; ++i) buzz_pipeline_frame(4);
    assert(!buzz_loading && !buzz_cache.length);
    for (int i = 0; i < 30; ++i) buzz_pipeline_frame(500);
    assert(buzz_loading == -1 && buzz_cache.length == sizeof blob);
    buzz_cache_shutdown();
    assert(!buzz_loading && !buzz_cache.handle && destroys == 1);
    buzz_cache_init();
    assert(loads == 1);
    incomplete = 1;
    ++blob.payload;
    buzz_cache_save(); /* Must leave previous data intact. */
    --blob.payload;
    buzz_cache_shutdown();
    incomplete = 0;
    reject = 1;
    buzz_cache_init();
    assert(loads == 2 && creates == 4 && buzz_cache.handle);
    buzz_cache_shutdown();
    ++gpu.pipelineCacheUUID[0];
    buzz_cache_init();
    assert(loads == 2);
    buzz_cache_shutdown();
    --gpu.pipelineCacheUUID[0];
    buzz_cache_init();
    assert(loads == 3);
    FILE* f = fopen(buzz_cache.path, "r+b");
    assert(f && !fseek(f, -1, SEEK_END) && fputc(42, f) != EOF && !fclose(f));
    buzz_cache_shutdown();
    buzz_cache_init();
    assert(loads == 3 && !buzz_cache.length);
    f = fopen(buzz_cache.path, "wb");
    assert(f && fputc(1, f) != EOF && !fclose(f));
    buzz_cache_shutdown();
    reject = 1;
    buzz_cache_init();
    assert(loads == 3 && !buzz_cache.handle);
    assert(!remove(buzz_cache.path));
    buzz_cache_shutdown();
    assert(destroys == 6);
    puts("PASS: checkpoint, resume, rejected cache retry, driver identity, partial data and corruption");
    return 0;
}
