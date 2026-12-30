#pragma once
/* Included by the Vulkan adapter. Workers share the internally synchronized pipeline cache.
 * The recorder joins them before checkpointing or teardown.
 * Keep WSI and ImGui pipelines on their existing independent paths. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

#define BUZZ_VK_CACHE_LIMIT (32u * 1024u * 1024u)
typedef struct {
    uint32_t version, driver, pointer_bytes, length, checksum;
} buzz_cache_header;

static struct {
    VkPipelineCache handle;
    PFN_vkGetPipelineCacheData get;
    PFN_vkDestroyPipelineCache destroy;
    VkPhysicalDeviceProperties gpu;
    char path[128];
    uint32_t saved, checksum, length, countdown;
} buzz_cache;

/* Corruption detection for disposable driver data, including short writes. */
static uint32_t buzz_cache_checksum(const unsigned char* data, size_t size)
{
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 16777619u;
    return hash;
}

static int buzz_cache_compatible(const void* bytes, size_t size)
{
    VkPipelineCacheHeaderVersionOne h;
    if (size < sizeof h || size > BUZZ_VK_CACHE_LIMIT) return 0;
    memcpy(&h, bytes, sizeof h);
    return h.headerSize == sizeof h && h.headerVersion == VK_PIPELINE_CACHE_HEADER_VERSION_ONE &&
           h.vendorID == buzz_cache.gpu.vendorID && h.deviceID == buzz_cache.gpu.deviceID &&
           !memcmp(h.pipelineCacheUUID, buzz_cache.gpu.pipelineCacheUUID, VK_UUID_SIZE);
}

static void* buzz_cache_read(size_t* size)
{
    FILE* file = fopen(buzz_cache.path, "rb");
    if (!file) return NULL;
    buzz_cache_header h;
    unsigned char* bytes = NULL;
    if (fread(&h, sizeof h, 1, file) == 1 && h.version == 1 &&
        h.driver == buzz_cache.gpu.driverVersion && h.pointer_bytes == sizeof(void*) &&
        h.length >= sizeof(VkPipelineCacheHeaderVersionOne) && h.length <= BUZZ_VK_CACHE_LIMIT) {
        bytes = malloc(h.length);
        if (bytes && fread(bytes, 1, h.length, file) == h.length && fgetc(file) == EOF &&
            !ferror(file) && buzz_cache_compatible(bytes, h.length) &&
            buzz_cache_checksum(bytes, h.length) == h.checksum) {
            *size = h.length;
            buzz_cache.length = h.length;
            buzz_cache.checksum = h.checksum;
        } else {
            free(bytes);
            bytes = NULL;
        }
    }
    fclose(file);
    if (!bytes) VK_LOG("ignoring incompatible or incomplete pipeline cache\n");
    return bytes;
}

static void buzz_cache_init(void)
{
    const char* enable = getenv("BUZZ_VK_PIPELINE_CACHE");
    if (enable && strcmp(enable, "1")) return;
    PFN_vkCreatePipelineCache create = (PFN_vkCreatePipelineCache)
        pvkGetDeviceProcAddr(s_vk.device, "vkCreatePipelineCache");
    buzz_cache.get = (PFN_vkGetPipelineCacheData)pvkGetDeviceProcAddr(s_vk.device, "vkGetPipelineCacheData");
    buzz_cache.destroy = (PFN_vkDestroyPipelineCache)pvkGetDeviceProcAddr(s_vk.device, "vkDestroyPipelineCache");
    if (!create || !buzz_cache.get || !buzz_cache.destroy) return;
    pvkGetPhysicalDeviceProperties(s_vk.phys, &buzz_cache.gpu);
    snprintf(buzz_cache.path, sizeof buzz_cache.path, "vulkan-cache/%08x-%08x-%08x.bin",
             buzz_cache.gpu.vendorID, buzz_cache.gpu.deviceID, buzz_cache.gpu.driverVersion);
    VkPipelineCacheCreateInfo info = { .sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    void* data = buzz_cache_read(&info.initialDataSize);
    info.pInitialData = data;
    VkResult result = create(s_vk.device, &info, NULL, &buzz_cache.handle);
    free(data);
    if (result != VK_SUCCESS && info.initialDataSize) {
        VK_LOG("driver rejected pipeline cache (%d), retrying empty\n", (int)result);
        info.initialDataSize = buzz_cache.length = 0;
        info.pInitialData = NULL;
        result = create(s_vk.device, &info, NULL, &buzz_cache.handle);
    }
    if (result != VK_SUCCESS) {
        buzz_cache.handle = VK_NULL_HANDLE;
        VK_LOG("pipeline cache unavailable (%d), continuing without it\n", (int)result);
    } else VK_LOG("pipeline cache initialized with %zu bytes\n", info.initialDataSize);
}

static int buzz_cache_write(const buzz_cache_header* header, const void* data)
{
    char temp[180];
#ifdef _WIN32
    CreateDirectoryA("vulkan-cache", NULL);
    unsigned long pid = GetCurrentProcessId();
#else
    mkdir("vulkan-cache", 0700);
    unsigned long pid = (unsigned long)getpid();
#endif
    snprintf(temp, sizeof temp, "%s.%lu.tmp", buzz_cache.path, pid);
    FILE* file = fopen(temp, "wbx");
    if (!file) return 0;
    int ok = fwrite(header, sizeof *header, 1, file) == 1 &&
             fwrite(data, 1, header->length, file) == header->length;
    if (fclose(file)) ok = 0;
#ifdef _WIN32
    if (ok && MoveFileExA(temp, buzz_cache.path, MOVEFILE_REPLACE_EXISTING)) return 1;
#else
    if (ok && !rename(temp, buzz_cache.path)) return 1;
#endif
    remove(temp);
    return 0;
}

static void buzz_cache_save(void)
{
    size_t size = 0;
    if (!buzz_cache.handle ||
        buzz_cache.get(s_vk.device, buzz_cache.handle, &size, NULL) != VK_SUCCESS ||
        size <= sizeof(VkPipelineCacheHeaderVersionOne) || size > BUZZ_VK_CACHE_LIMIT) return;
    unsigned char* data = malloc(size);
    if (!data) return;
    const size_t capacity = size;
    if (buzz_cache.get(s_vk.device, buzz_cache.handle, &size, data) == VK_SUCCESS &&
        size <= capacity && size > sizeof(VkPipelineCacheHeaderVersionOne) && buzz_cache_compatible(data, size)) {
        const buzz_cache_header header = {1, buzz_cache.gpu.driverVersion, sizeof(void*),
                                          (uint32_t)size, buzz_cache_checksum(data, size)};
        if (header.length != buzz_cache.length || header.checksum != buzz_cache.checksum) {
            if (buzz_cache_write(&header, data)) {
                buzz_cache.length = header.length;
                buzz_cache.checksum = header.checksum;
                VK_LOG("saved %zu bytes of pipeline cache\n", size);
            } else VK_LOG("pipeline cache write failed; keeping previous file\n");
        }
    }
    free(data);
}

/* The Android UI thread must never take a Vulkan lock. Zero means idle,
 * positive values count pipeline work within one frame, -1 ends polling. */
static int buzz_loading;
static struct {
    uint64_t start;
    uint32_t created, attempts, failures;
    int finished;
} buzz_pipelines;

#ifdef __ANDROID__
int buzz_vk_loading(void)
{
    return __atomic_load_n(&buzz_loading, __ATOMIC_RELAXED);
}
#endif

static void buzz_pipeline_begin(void)
{
    if (!buzz_pipelines.start) buzz_pipelines.start = ps3_ft_now();
    ++buzz_pipelines.attempts;
    if (!buzz_pipelines.finished)
        __atomic_store_n(&buzz_loading, (int)buzz_pipelines.attempts, __ATOMIC_RELAXED);
}

static VkResult buzz_graphics_pipeline(const VkGraphicsPipelineCreateInfo* info, VkPipeline* pipeline)
{
    const VkResult rc = pvkCreateGraphicsPipelines(s_vk.device, buzz_cache.handle, 1, info, NULL, pipeline);
    if (rc == VK_SUCCESS) __atomic_fetch_add(&buzz_pipelines.created, 1, __ATOMIC_RELAXED);
    else {
        __atomic_fetch_add(&buzz_pipelines.failures, 1, __ATOMIC_RELAXED);
        VK_LOG("engine: vkCreateGraphicsPipelines failed (%d)\n", (int)rc);
    }
    return rc;
}

static void buzz_pipeline_frame(uint32_t draws)
{
    if (!buzz_pipelines.finished) {
        /* Same separation between startup and studio as automatic calibration. */
        buzz_pipelines.finished = draws > 50;
        __atomic_store_n(&buzz_loading, buzz_pipelines.finished ? -1 : 0, __ATOMIC_RELAXED);
    }
    if (buzz_pipelines.start) {
        const double ms = (ps3_ft_now() - buzz_pipelines.start) * 1e-6;
        if (ms >= 250 || buzz_pipelines.attempts >= 32 || buzz_pipelines.failures)
            VK_LOG("pipeline work to frame submit: %.1f ms, requests=%u failures=%u draws=%u\n",
                   ms, buzz_pipelines.attempts, buzz_pipelines.failures, draws);
        buzz_pipelines.start = buzz_pipelines.attempts = buzz_pipelines.failures = 0;
    }
    /* Exit can bypass teardown on mobile. Checkpoint after the first burst,
     * outside the present lock and off the first visible frame. */
    if (!buzz_cache.handle || !buzz_pipelines.finished) return;
    if (!buzz_cache.countdown && buzz_pipelines.created - buzz_cache.saved >= (buzz_cache.saved ? 256u : 32u))
        buzz_cache.countdown = 30;
    if (buzz_cache.countdown && !--buzz_cache.countdown) {
        buzz_cache.saved = buzz_pipelines.created;
        buzz_cache_save();
    }
}

static void buzz_cache_shutdown(void)
{
    if (buzz_cache.handle) {
        if (buzz_pipelines.created != buzz_cache.saved) buzz_cache_save();
        buzz_cache.destroy(s_vk.device, buzz_cache.handle, NULL);
    }
    memset(&buzz_cache, 0, sizeof buzz_cache);
    memset(&buzz_pipelines, 0, sizeof buzz_pipelines);
    __atomic_store_n(&buzz_loading, 0, __ATOMIC_RELAXED);
}
