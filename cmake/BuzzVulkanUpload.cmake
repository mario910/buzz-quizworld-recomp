# Retain the pinned SDK. Compose with the platform adapter before wait tracing.
option(BUZZ_VK_BATCH_UPLOAD "Queue immutable texture uploads with draw batches" OFF)
option(BUZZ_VK_DESCRIPTOR_BATCH "Reuse retired immutable draw descriptor sets" OFF)
option(BUZZ_VK_DESCRIPTOR_WRITES "Skip unchanged bindings of retired draw descriptor sets" OFF)
option(BUZZ_VK_UNIFORM_REUSE "Reuse identical immutable constants within a draw batch" OFF)
option(BUZZ_VK_DRAW_STATE "Reuse exact draw state within one render pass" OFF)
if(BUZZ_EXPERIMENTAL_VULKAN)
    if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(upload_input "${patched_vulkan}")
    else()
        set(upload_input "${PS3RECOMP_DIR}/libs/video/rsx_vulkan_backend.c")
    endif()
    file(READ "${upload_input}" upload_text)
    string(REPLACE "\r\n" "\n" upload_text "${upload_text}")
    macro(buzz_upload_replace old new)
        string(FIND "${upload_text}" "${old}" upload_found)
        if(upload_found EQUAL -1)
            message(FATAL_ERROR "Vulkan upload adapter no longer matches SDK: ${old}")
        endif()
        string(REPLACE "${old}" "${new}" upload_text "${upload_text}")
    endmacro()
    # Use the SDK translator and its exact cache identity in the adapter.
    set(spirv_source "${PS3RECOMP_DIR}/libs/video/rsx_shader_spirv.cpp")
    get_source_file_property(spirv_defs "${spirv_source}" TARGET_DIRECTORY ps3recomp_runtime COMPILE_DEFINITIONS)
    set(buzz_parallel_spirv OFF)
    if(spirv_defs AND "PS3RECOMP_HAVE_SPIRV_TRANSLATION=1" IN_LIST spirv_defs)
        get_target_property(spirv_sources ps3recomp_runtime SOURCES)
        list(REMOVE_ITEM spirv_sources "${spirv_source}")
        set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${spirv_sources}")
        set(spirv_adapter "${CMAKE_CURRENT_BINARY_DIR}/buzz_shader_spirv.cpp")
        file(READ "${spirv_source}" spirv_text)
        foreach(anchor IN ITEMS "cache_store(path, key, spirv);" "c.map.clear();"
                "extern \"C\" int rsx_hlsl_to_spirv_available(void) { return 1; }")
            string(FIND "${spirv_text}" "${anchor}" found)
            if(found EQUAL -1)
                message(FATAL_ERROR "Vulkan shader cache no longer matches SDK: ${anchor}")
            endif()
        endforeach()
        string(REPLACE "cache_store(path, key, spirv);"
            "buzz_shader_writer().write(path, key, spirv);" spirv_text "${spirv_text}")
        string(REPLACE "c.map.clear();" "buzz_shader_writer().flush(); c.map.clear();" spirv_text "${spirv_text}")
        string(REPLACE "extern \"C\" int rsx_hlsl_to_spirv_available(void) { return 1; }"
            [=[#include "vulkan_shader_writer.h"
static BuzzShaderWriter& buzz_shader_writer() {
    const char* setting = getenv("BUZZ_VK_ASYNC_SHADER_CACHE");
    static BuzzShaderWriter writer(cache_store, !setting || strcmp(setting, "0") != 0);
    return writer;
}
extern "C" int rsx_hlsl_to_spirv_available(void) { return 1; }]=] spirv_text "${spirv_text}")
        set(buzz_parallel_spirv ON)
        string(REPLACE [=[    static bool inited = false;
    if (!inited) {
        if (!glslang::InitializeProcess()) return false;
        inited = true;
    }
    return true;]=] [=[    static const bool ready = glslang::InitializeProcess();
    return ready;]=] spirv_text "${spirv_text}")
        string(REPLACE "#include \"vulkan_shader_writer.h\""
            "#include \"vulkan_shader_writer.h\"\n#include \"vulkan_compile_bridge.h\"" spirv_text "${spirv_text}")
        # Keep identical keys serialized, but let independent glslang objects
        # parse and link concurrently. Only the map and stats share a lock.
        string(REPLACE [=[    std::lock_guard<std::mutex> guard(c.lock);
    const std::string key = cache_key(hlsl, stage);]=]
            [=[    const std::string key = cache_key(hlsl, stage);
    static std::mutex stripes[64];
    std::lock_guard<std::mutex> same_key(stripes[std::hash<std::string>{}(key) % 64]);
    std::unique_lock<std::mutex> guard(c.lock);]=] spirv_text "${spirv_text}")
        string(REPLACE "            if (translate(hlsl, stage, spirv, log, log_size)) return -1;"
            "            guard.unlock();\n            if (translate(hlsl, stage, spirv, log, log_size)) return -1;\n            guard.lock();"
            spirv_text "${spirv_text}")
        foreach(marker IN ITEMS "static const bool ready = glslang::InitializeProcess();" "guard.unlock();" "same_key(stripes")
            string(FIND "${spirv_text}" "${marker}" found)
            if(found EQUAL -1)
                message(FATAL_ERROR "Vulkan compiler adapter mismatch: ${marker}")
            endif()
        endforeach()
        file(CONFIGURE OUTPUT "${spirv_adapter}" CONTENT "${spirv_text}" @ONLY)
        target_sources(ps3recomp_runtime PRIVATE "${spirv_adapter}")
        set_source_files_properties("${spirv_adapter}" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
            COMPILE_DEFINITIONS "${spirv_defs}" INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/video;${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    buzz_upload_replace("static int vk_load_device_functions(void)"
        "#include \"vulkan_pipeline_cache.h\"\n\nstatic int vk_load_device_functions(void)")
    buzz_upload_replace("    if (vk_load_device_functions()) return -1;"
        "    if (vk_load_device_functions()) return -1;\n    buzz_cache_init();")
    buzz_upload_replace("        pvkDestroyDevice(s_vk.device, NULL);"
        "        buzz_cache_shutdown();\n        pvkDestroyDevice(s_vk.device, NULL);")
    buzz_upload_replace("    if (vk_eng_translate(vs_hlsl, RSX_SHADER_STAGE_VERTEX, &P->vs)) return 0;"
        "    buzz_pipeline_begin();\n    if (vk_eng_translate(vs_hlsl, RSX_SHADER_STAGE_VERTEX, &P->vs)) return 0;")
    buzz_upload_replace([=[    if (pvkCreateGraphicsPipelines(s_vk.device, VK_NULL_HANDLE, 1, &gci, NULL,
                                   &P->variant[topo_idx]) != VK_SUCCESS) {
        VK_LOG("engine: vkCreateGraphicsPipelines failed\\n");]=]
        "    if (buzz_graphics_pipeline(&gci, &P->variant[topo_idx]) != VK_SUCCESS) {")
    buzz_upload_replace("pvkCreateComputePipelines(s_vk.device, VK_NULL_HANDLE, 1, &cpi"
        "pvkCreateComputePipelines(s_vk.device, buzz_cache.handle, 1, &cpi")
    buzz_upload_replace("    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);\n    vk_mutex_lock(&s_vk.present_mu);"
        "    vk_eng_obj* o = vk_eng_get(surface, VK_ENG_COLOR);\n    const u32 recorded_draws = s_vk.frame_draw_calls;\n    vk_mutex_lock(&s_vk.present_mu);")
    buzz_upload_replace("        vk_present_record_end(cb);\n    }\n    vk_mutex_unlock(&s_vk.present_mu);\n    s_g.last_draws"
        "        vk_present_record_end(cb);\n    }\n    vk_mutex_unlock(&s_vk.present_mu);\n    buzz_pipeline_frame(recorded_draws);\n    buzz_upload_end_frame();\n    s_g.last_draws")
    if(ANDROID)
        # Cover the draw and presentation threads independently, including
        # calls that never return. Keep wait-trace wrappers composable.
        buzz_upload_replace("static int vk_load_device_functions(void)"
            "#include \"vulkan_startup_trace.h\"\nstatic int vk_load_device_functions(void)")
        buzz_upload_replace("    s_vk.bc_ok = have.textureCompressionBC ? 1 : 0;"
            "    s_vk.bc_ok = have.textureCompressionBC ? 1 : 0;\n    { VkPhysicalDeviceProperties props; pvkGetPhysicalDeviceProperties(s_vk.phys, &props); buzz_trace_device(&props, s_vk.bc_ok); }")
        buzz_upload_replace("    s_vk.presented++;"
            "    s_vk.presented++;\n    if (buzz_trace_active()) buzz_trace_complete(s_vk.presented, s_vk.present_draw_calls, ps3_ft_now());")
        buzz_upload_replace("    r = vk_queue_present(&pi);"
            "    r = BUZZ_TRACE_CALL(BUZZ_PRESENT, vk_queue_present(&pi));\n    buzz_trace_presented(r, s_vk.presented, s_vk.present_draw_calls);")
        macro(buzz_startup_call stage expression)
            buzz_upload_replace("${expression}" "BUZZ_TRACE_CALL(BUZZ_${stage}, ${expression})")
        endmacro()
        buzz_startup_call(VS "vk_eng_translate(vs_hlsl, RSX_SHADER_STAGE_VERTEX, &P->vs)")
        buzz_startup_call(FS "vk_eng_translate(ps_hlsl, RSX_SHADER_STAGE_FRAGMENT, &P->fs)")
        buzz_startup_call(PIPE "buzz_graphics_pipeline(&gci, &P->variant[topo_idx])")
        buzz_startup_call(SUBMIT "pvkQueueSubmit(s_vk.queue, 1, si, fence)")
        buzz_startup_call(ACQUIRE "pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,\n                                        s_vk.sem_acquire, VK_NULL_HANDLE, &idx)")
        buzz_startup_call(FENCE "pvkWaitForFences(s_vk.device,1,&s_batch.context_fence[i],VK_TRUE,UINT64_MAX)")
        foreach(fence IN ITEMS fence present_fence window_fence)
            buzz_startup_call(FENCE "pvkWaitForFences(s_vk.device, 1, &s_vk.${fence}, VK_TRUE, UINT64_MAX)")
        endforeach()
    endif()
    # Surface format lists can exceed 64 entries (Wayland) or grow between
    # the count and fill queries. Keep the pinned SDK and selection policy.
    buzz_upload_replace("static int vk_create_swapchain(void)"
        "#include \"vulkan_surface_formats.h\"\n\nstatic int vk_create_swapchain(void)")
    buzz_upload_replace([=[
    u32 nf = 0;
    VK_CHECK(pvkGetPhysicalDeviceSurfaceFormatsKHR(s_vk.phys, s_vk.surface, &nf, NULL),
             "vkGetPhysicalDeviceSurfaceFormatsKHR");
    if (nf == 0) { VK_LOG("surface reports no formats\\n"); return -1; }
    if (nf > 64) nf = 64;
    VkSurfaceFormatKHR fmts[64];
    VK_CHECK(pvkGetPhysicalDeviceSurfaceFormatsKHR(s_vk.phys, s_vk.surface, &nf, fmts),
             "vkGetPhysicalDeviceSurfaceFormatsKHR");
    /* UNORM, not SRGB: the offscreen target holds the guest's values as-is. */
    VkSurfaceFormatKHR fmt = fmts[0];
    if (nf == 1 && fmts[0].format == VK_FORMAT_UNDEFINED) {
        fmt.format = VK_FORMAT_B8G8R8A8_UNORM;
    } else {
        static const VkFormat pref[] = { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM };
        int found = 0;
        for (size_t k = 0; k < 2 && !found; k++)
            for (u32 i = 0; i < nf; i++)
                if (fmts[i].format == pref[k]) { fmt = fmts[i]; found = 1; break; }
    }
]=] [=[
    VkSurfaceFormatKHR fmt;
    VK_CHECK(buzz_vk_choose_surface_format(pvkGetPhysicalDeviceSurfaceFormatsKHR,
             s_vk.phys, s_vk.surface, &fmt), "surface format enumeration");
]=])
    if(WIN32)
        # Win32 WSI queries inherit the calling thread's DPI context, not the
        # per-monitor-aware HWND's. Keep physical pixels for the WHOLE query /
        # create operation, and restore the caller even on VK_CHECK failures.
        buzz_upload_replace("static int vk_create_swapchain(void)"
            "static int vk_create_swapchain_pixels(void)")
        buzz_upload_replace("static void vk_swapchain_lost(void)" [=[
static int vk_create_swapchain(void)
{
    void* previous_dpi = rsx_host_window_dpi_enter();
    const int result = vk_create_swapchain_pixels();
    rsx_host_window_dpi_leave(previous_dpi);
    return result;
}

static void vk_swapchain_lost(void)
]=])
        buzz_upload_replace("        RECT client={0};GetClientRect(s_vk.window,&client);w=client.right;hh=client.bottom;" [=[
        unsigned cw = 0, ch = 0;
        if (!rsx_host_window_client(&s_host_window, &cw, &ch)) return -1;
        w = (int)cw; hh = (int)ch;
]=])
        buzz_upload_replace("      s_vk.sc_client_w=cw;s_vk.sc_client_h=ch; }" [=[
      s_vk.sc_client_w=cw;s_vk.sc_client_h=ch;
      VK_LOG("physical client %ux%u, swapchain extent %ux%u (Windows DPI excluded)\\n", cw, ch, ext.width, ext.height); }
]=])
        # Acquire and present compare the swapchain with the window size seen
        # from the calling thread. Outside the bracket, a scaled desktop
        # (e.g. 175%) reports virtualized coordinates, every frame comes back
        # SUBOPTIMAL/OUT_OF_DATE and the swapchain is recreated per frame:
        # a black or white window while the game renders normally.
        buzz_upload_replace([=[
    VkResult r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                        s_vk.sem_acquire, VK_NULL_HANDLE, &idx);
]=] [=[
    void* acquire_dpi = rsx_host_window_dpi_enter();
    VkResult r = pvkAcquireNextImageKHR(s_vk.device, s_vk.swapchain, UINT64_MAX,
                                        s_vk.sem_acquire, VK_NULL_HANDLE, &idx);
    rsx_host_window_dpi_leave(acquire_dpi);
]=])
        buzz_upload_replace("    r = vk_queue_present(&pi);\n" [=[
    { void* present_dpi = rsx_host_window_dpi_enter();
      r = vk_queue_present(&pi);
      rsx_host_window_dpi_leave(present_dpi); }
]=])
    endif()
    buzz_upload_replace("    int async_requested,async_ready;"
        "    int async_requested,async_ready;\n    int upload_mode;\n    vk_buffer upload_ring[4];\n    VkDeviceSize upload_head[4];")
    buzz_upload_replace("    s_batch.context_inflight[i]=0;"
        "    s_batch.context_inflight[i]=0;\n    s_batch.upload_head[i]=0; /* fence completed */")
    buzz_upload_replace("        if(result){s_batch.failed=1;return -1;}"
        "        if(result){s_batch.failed=1;return -1;}\n        if(!asynchronous)s_batch.upload_head[s_batch.active_context]=0;")
    buzz_upload_replace("/* Copy `rows` rows of `w` texels"
        "#include \"vulkan_upload_batch.h\"\n\n/* Copy `rows` rows of `w` texels")
    buzz_upload_replace("    if (tight > row_bytes) tight = row_bytes;\n    vk_buffer st = {0};"
        "    if (tight > row_bytes) tight = row_bytes;\n    const int queued=buzz_vk_upload_batch(img,layer,mip,x,y,z,w,h,tight,rows,src,row_bytes);\n    if(queued)return queued>0?0:-1;\n    vk_buffer st = {0};")
    # Device idle here also covers error cleanup; normal lifetime is fence-owned.
    buzz_upload_replace("        vk_device_idle();\n        for(u32 i=0;i<4;i++){"
        "        vk_device_idle();\n        for(u32 i=0;i<4;i++){\n            vk_destroy_buffer(&s_batch.upload_ring[i]);\n            s_batch.upload_head[i]=0;")
    buzz_upload_replace("static void vk_destroy_image(vk_image* im)"
        "#include \"vulkan_descriptor_writes.h\"\n\nstatic void vk_destroy_image(vk_image* im)")
    buzz_upload_replace("    pvkUpdateDescriptorSets(s_vk.device, n, w, 0, NULL);"
        "    buzz_descriptor_write(s_vk.device, set, split, bi, si, ii, n, w);")
    buzz_upload_replace("static int vk_batch_async_init(void)"
        "#include \"vulkan_descriptor_batch.h\"\n\nstatic int vk_batch_async_init(void)")
    buzz_upload_replace("pvkAllocateDescriptorSets(s_vk.device, &ai, &set)"
        "buzz_descriptor_allocate(&ai, &set)")
    buzz_upload_replace("pvkCreateDescriptorPool(s_vk.device, &ci, NULL, &s_batch.descriptors)"
        "buzz_descriptor_create(s_vk.device, &ci, NULL, &s_batch.descriptors)")
    if(BUZZ_VK_DESCRIPTOR_BATCH)
        set(descriptor_default 1)
    else()
        set(descriptor_default 0)
    endif()
    set(upload_text "#ifndef BUZZ_VK_DESCRIPTOR_BATCH_DEFAULT\n#define BUZZ_VK_DESCRIPTOR_BATCH_DEFAULT ${descriptor_default}\n#endif\n${upload_text}")
    if(BUZZ_VK_DESCRIPTOR_WRITES)
        set(descriptor_writes_default 1)
    else()
        set(descriptor_writes_default 0)
    endif()
    set(upload_text "#ifndef BUZZ_VK_DESCRIPTOR_WRITES_DEFAULT\n#define BUZZ_VK_DESCRIPTOR_WRITES_DEFAULT ${descriptor_writes_default}\n#endif\n${upload_text}")
    # Arm Mali corrupts the first draw of a render pass with too many vertices.
    buzz_upload_replace("static void vk_batch_copy_slice("
        "#include \"vulkan_pass_budget.h\"

static void vk_batch_copy_slice(")
    buzz_upload_replace("        s_batch.pass == rp && s_batch.framebuffer == fb;"
        "        s_batch.pass == rp && s_batch.framebuffer == fb &&
        buzz_pass_has_room(vertex_count, vbytes);
    buzz_pass_add(reuse_pass, vertex_count, vbytes);")
    # Devices without textureCompressionBC (most Mali GPUs): the SDK refuses BC
    # textures there. Create RGBA8 images instead and decode at upload.
    buzz_upload_replace("    u32      block;                  /* bytes per 4x4 block, 0 = not BC     */"
        "    u32      block;                  /* bytes per 4x4 block, 0 = not BC     */
    u8       bc_decode;              /* 1-3: BC1-3 decoded to RGBA8 at upload */")
    buzz_upload_replace("static u32 vk_eng_texture_create_impl("
        "#include \"vulkan_bc_fallback.h\"

static u32 vk_eng_texture_create_impl(")
    buzz_upload_replace("    const VkFormat vf = vk_eng_format(fmt, &bpp);
    const int bc = (fmt == RSX_BE_FMT_BC1"
        "    const u8 bc_decode = buzz_bc_fallback(fmt);
    const VkFormat vf = vk_eng_format(bc_decode ? RSX_BE_FMT_R8G8B8A8 : fmt, &bpp);
    const int bc = !bc_decode && (fmt == RSX_BE_FMT_BC1")
    buzz_upload_replace("    o->bpp = bc ? 0 : bpp; o->block = bc ? bpp : 0;"
        "    o->bpp = bc ? 0 : bpp; o->block = bc ? bpp : 0; o->bc_decode = bc_decode;")
    buzz_upload_replace("    /* A BC row is a row of 4x4 blocks; the engine's `rows` already counts them. */"
        "    if (o->bc_decode) {
        src = buzz_bc_texels(o->bc_decode, w, h, src, row_bytes, rows);
        if (!src) return;
        row_bytes = w * 4u; rows = h;
    }
    /* A BC row is a row of 4x4 blocks; the engine's `rows` already counts them. */")
    buzz_upload_replace("    const u32 rows = o->block ? (h + 3u) / 4u : h;"
        "    if (o->bc_decode) {
        src = buzz_bc_texels(o->bc_decode, w, h, src, row_bytes, (h + 3u) / 4u);
        if (!src) return;
        row_bytes = w * 4u;
    }
    const u32 rows = o->block ? (h + 3u) / 4u : h;")
    set(upload_output "${CMAKE_CURRENT_BINARY_DIR}/buzz_rsx_vulkan_upload.c")
    buzz_upload_replace("static int vk_batch_flush(void);"
        "static void buzz_uniform_reset(void);\nstatic int vk_batch_flush(void);")
    buzz_upload_replace("        s_batch.draws=s_batch.clear_commands=s_batch.sets=0;"
        "        s_batch.draws=s_batch.clear_commands=s_batch.sets=0;\n        buzz_uniform_reset();")
    buzz_upload_replace("    memset(&s_batch, 0, sizeof s_batch);"
        "    memset(&s_batch, 0, sizeof s_batch);\n    buzz_uniform_reset();")
    buzz_upload_replace("    vk_destroy_buffer(&s_batch.ring_constants);"
        "    buzz_uniform_reset();\n    vk_destroy_buffer(&s_batch.ring_constants);")
    buzz_upload_replace("static void vk_eng_bind_vs_constants("
        "#include \"vulkan_uniform_reuse.h\"\n\nstatic void vk_eng_bind_vs_constants(")
    buzz_upload_replace("    memcpy(s_batch.limit ? s_e2.vs_shadow : s_g.ubo.ptr, data, bytes);"
        "    buzz_uniform_update(0,s_batch.limit ? s_e2.vs_shadow : s_g.ubo.ptr,data,bytes);")
    buzz_upload_replace("    memcpy(s_batch.limit ? s_e2.ps_shadow : (u8*)s_g.ubo.ptr + s_g.ps_off, data, bytes);"
        "    buzz_uniform_update(1,s_batch.limit ? s_e2.ps_shadow : (u8*)s_g.ubo.ptr + s_g.ps_off,data,bytes);")
    buzz_upload_replace("        { constants, base + s_g.ps_off, s_e2.ps_bytes ? s_e2.ps_bytes : 16u },\n    };"
        "        { constants, base + s_g.ps_off, s_e2.ps_bytes ? s_e2.ps_bytes : 16u },\n    };\n    buzz_uniform_bind(ring,bi);")
    buzz_upload_replace("static VkDescriptorSet vk_eng_write_descriptors("
        "#include \"vulkan_uniform_sets.h\"\n\nstatic VkDescriptorSet vk_eng_write_descriptors(")
    buzz_upload_replace("    buzz_descriptor_write(s_vk.device, set, split, bi, si, ii, n, w);"
        "    if(ring && override && buzz_uniform_sets_enabled()) {\n        const VkDescriptorSet shared=buzz_uniform_set_find(split,bi,si,ii);\n        if(shared){buzz_descriptor_pending=NULL;return shared;}\n    }\n    buzz_descriptor_write(s_vk.device, set, split, bi, si, ii, n, w);\n    if(ring && override && buzz_uniform_sets_enabled())buzz_uniform_set_remember(set,split,bi,si,ii);")
    buzz_upload_replace("    memcpy((u8*)s_batch.ring_constants.ptr + uniform, s_e2.vs_shadow,\n           s_e2.vs_bytes ? s_e2.vs_bytes : 16u);\n    memcpy((u8*)s_batch.ring_constants.ptr + uniform + s_g.ps_off, s_e2.ps_shadow,\n           s_e2.ps_bytes ? s_e2.ps_bytes : 16u);"
        "    if(!buzz_uniform_enabled()) {\n        memcpy((u8*)s_batch.ring_constants.ptr + uniform, s_e2.vs_shadow,\n               s_e2.vs_bytes ? s_e2.vs_bytes : 16u);\n        memcpy((u8*)s_batch.ring_constants.ptr + uniform + s_g.ps_off, s_e2.ps_shadow,\n               s_e2.ps_bytes ? s_e2.ps_bytes : 16u);\n    }")
    if(BUZZ_VK_DRAW_STATE)
        buzz_upload_replace("static void vk_eng_draw(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,"
            "#include \"vulkan_draw_state.h\"\n\nstatic void vk_eng_draw(void* user, rsx_topology topology, const void* vertices, u32 vertex_count,")
        buzz_upload_replace("    } else __atomic_fetch_add(&s_batch.reused_passes,1,__ATOMIC_RELAXED);\n    pvkCmdBindPipeline(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipe);"
            "    } else __atomic_fetch_add(&s_batch.reused_passes,1,__ATOMIC_RELAXED);\n    buzz_draw_state_begin(reuse_pass,pipe);")
        buzz_upload_replace("    pvkCmdSetViewport(s_vk.cmd, 0, 1, &vp);\n    pvkCmdSetScissor(s_vk.cmd, 0, 1, &sc);\n    pvkCmdSetStencilReference(s_vk.cmd, VK_STENCIL_FACE_FRONT_AND_BACK, s_e2.stencil_ref & 0xFFu);\n    if (s_vk.depth_bounds_ok)\n        pvkCmdSetDepthBounds(s_vk.cmd, s_e2.depth_bounds[0], s_e2.depth_bounds[1]);\n    pvkCmdBindDescriptorSets(s_vk.cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,\n                             (P->cube_mask | P->vol_mask) ? s_e2.split_pipe_layout : s_g.pipe_layout,\n                             0, 1, &set, 0, NULL);"
            "    buzz_draw_viewport(&vp);\n    buzz_draw_scissor(&sc);\n    buzz_draw_stencil(s_e2.stencil_ref & 0xFFu);\n    if(s_vk.depth_bounds_ok)buzz_draw_depth(s_e2.depth_bounds[0],s_e2.depth_bounds[1]);\n    buzz_draw_descriptor((P->cube_mask | P->vol_mask) ? s_e2.split_pipe_layout : s_g.pipe_layout,set);")
        set(upload_text "#ifndef BUZZ_VK_DRAW_STATE_DEFAULT\n#define BUZZ_VK_DRAW_STATE_DEFAULT 1\n#endif\n${upload_text}")
    endif()
    if(BUZZ_VK_UNIFORM_REUSE)
        set(uniform_default 1)
    else()
        set(uniform_default 0)
    endif()
    set(upload_text "#ifndef BUZZ_VK_UNIFORM_REUSE_DEFAULT\n#define BUZZ_VK_UNIFORM_REUSE_DEFAULT ${uniform_default}\n#endif\n${upload_text}")
    if(ANDROID)
        buzz_upload_replace("    const int queued=buzz_vk_upload_batch("
            "    if (buzz_trace_active()) ++buzz_trace.uploads;\n    const int queued=buzz_vk_upload_batch(")
    endif()
    if(BUZZ_VK_BATCH_UPLOAD)
        set(upload_default 1)
    else()
        set(upload_default 0)
    endif()
    set(upload_text "#ifndef BUZZ_VK_BATCH_UPLOAD_DEFAULT\n#define BUZZ_VK_BATCH_UPLOAD_DEFAULT ${upload_default}\n#endif\n${upload_text}")
    # New sampled images have no earlier uses. Record their first layout
    # transition in the same context as the upcoming burst of uploads.
    buzz_upload_replace([=[    if (vk_begin()) goto fail;
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
    if (vk_submit_and_wait()) goto fail;]=]
        [=[    const int queued_layout = buzz_queue_initial_layout();
    if (queued_layout < 0 || (!queued_layout && vk_begin())) goto fail;
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED);
    if (!queued_layout && vk_submit_and_wait()) goto fail;]=])
    # Retired source labels only release guest memory already copied by
    # the recorder. All real submission and resource hazards must drain.
    if(buzz_parallel_spirv)
        buzz_upload_replace("static void vk_eng_release(void* user, u32 handle)"
            "static void buzz_drain(void);\nstatic void buzz_before_upload(u32 texture);\nstatic void vk_eng_release(void* user, u32 handle)")
        buzz_upload_replace("    const u32 why = reason == RSX_BE_FLUSH_COMMAND_LABEL ? 4u :"
            "    buzz_drain();\n    const u32 why = reason == RSX_BE_FLUSH_COMMAND_LABEL ? 4u :")
        foreach(op IN ITEMS release shutdown clear_color clear_color_rect clear_depth_stencil
                present color_target_write readback color_region_snapshot color_snapshot depth_snapshot
                depth_readback depth_color_copy pipeline_release texture_upload texture_upload_3d)
            string(REGEX MATCH "static (void|int|u32) vk_eng_${op}\\([^;{}]*\\)\n\\{" signature "${upload_text}")
            if(NOT signature)
                message(FATAL_ERROR "Missing Vulkan boundary ${op}")
            endif()
            if(op MATCHES "^texture_upload")
                buzz_upload_replace("${signature}" "${signature}\n    buzz_before_upload(texture);")
            else()
                buzz_upload_replace("${signature}" "${signature}\n    buzz_drain();")
            endif()
        endforeach()
        buzz_upload_replace("static u32 vk_eng_pipeline_create("
            "#include \"vulkan_compile_jobs.h\"\nstatic u32 vk_eng_pipeline_create(")
        set(pipe_state [=[    P->rs = *rs;
    P->nslots = layout->count;
    P->stride = vertex_stride;
    P->rt_count = rt_count;
    P->rt_fmt = cf;
    P->cube_mask = vk_eng_cube_units(ps_hlsl);
    P->vol_mask = vk_eng_vol_units(ps_hlsl);
]=])
        buzz_upload_replace("${pipe_state}    P->used = 1;" "    P->used = 1;")
        buzz_upload_replace("    buzz_pipeline_begin();"
            "    buzz_pipeline_begin();\n${pipe_state}    if (buzz_defer(P, vs_hlsl, ps_hlsl)) { P->used = 1; return slot + 1u; }")
        buzz_upload_replace("static int vk_eng_translate(const char* hlsl, int stage, VkShaderModule* out)"
            "static int buzz_translate(const char* hlsl, int stage, VkShaderModule* out, u32* words_buf, char* log)")
        buzz_upload_replace("hlsl, stage, s_g.spv, VK_SPV_WORDS, &words, s_g.log, sizeof s_g.log"
            "hlsl, stage, words_buf, VK_SPV_WORDS, &words, log, 4096")
        buzz_upload_replace("stage == RSX_SHADER_STAGE_VERTEX ? \"vertex\" : \"fragment\", s_g.log"
            "stage == RSX_SHADER_STAGE_VERTEX ? \"vertex\" : \"fragment\", log")
        buzz_upload_replace([=[.codeSize = (size_t)words * 4u, .pCode = s_g.spv };
    return pvkCreateShaderModule(s_vk.device, &ci, NULL, out) == VK_SUCCESS ? 0 : -1;]=]
            [=[.codeSize = (size_t)words * 4u, .pCode = words_buf };
    if (pvkCreateShaderModule(s_vk.device, &ci, NULL, out) == VK_SUCCESS) return 0;
    *out = VK_NULL_HANDLE;
    return -1;
}
static int vk_eng_translate(const char* hlsl, int stage, VkShaderModule* out) {
    return buzz_translate(hlsl, stage, out, s_g.spv, s_g.log);]=])
        buzz_upload_replace("static VkPipeline vk_eng_variant(vk_eng_pipe* P, u32 topo_idx)"
            "static VkPipeline buzz_variant(vk_eng_pipe* P, u32 topo_idx, VkRenderPass rp, VkPipelineLayout layout)")
        buzz_upload_replace("    VkRenderPass rp = vk_eng_render_pass(P->rt_fmt, P->rt_count);"
            "    if (!rp) rp = vk_eng_render_pass(P->rt_fmt, P->rt_count);")
        buzz_upload_replace("    const VkPipelineLayout layout = (P->cube_mask | P->vol_mask) ? vk_eng_split_layout() : s_g.pipe_layout;"
            "    if (!layout) layout = (P->cube_mask | P->vol_mask) ? vk_eng_split_layout() : s_g.pipe_layout;")
        buzz_upload_replace("vk_eng_variant(P, (u32)topology - 1u)"
            "(P->vs && P->fs ? buzz_variant(P, (u32)topology - 1u, VK_NULL_HANDLE, VK_NULL_HANDLE) : VK_NULL_HANDLE)")
        buzz_upload_replace("static void vk_eng_draw(" "static void buzz_record_draw(")
        buzz_upload_replace("static void vk_eng_sc_color_target_write("
            "#include \"vulkan_compile_draws.h\"\nstatic void vk_eng_sc_color_target_write(")
    endif()
    file(CONFIGURE OUTPUT "${upload_output}" CONTENT "${upload_text}" @ONLY)
    get_target_property(upload_sources ps3recomp_runtime SOURCES)
    list(REMOVE_ITEM upload_sources "${upload_input}")
    set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${upload_sources}")
    target_sources(ps3recomp_runtime PRIVATE "${upload_output}")
    set_source_files_properties("${upload_output}" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
        INCLUDE_DIRECTORIES "${PS3RECOMP_DIR}/libs/video;${CMAKE_CURRENT_SOURCE_DIR}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${upload_input}")
endif()
