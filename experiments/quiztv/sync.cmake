if(name STREQUAL "cellSpurs.c")
    # Both geometry binaries already share the same pool when separate
    # JOBLISTs are merged. Accept the same pair within one list too.
    tv_replace("    for (u32 n = 1; n < count; ++n) {
        u32 job = first + n * stride;
        if (vm_read64(job) != raw || (vm_read32(job + 8) >> 16) != size_qw) return 0;
    }" [=[    /* Quiz TV mixed geometry list */
    u64 other = 0;
    u32 other_size = 0;
    for (u32 n = 1; n < count; ++n) {
        const u32 job = first + n * stride;
        const u64 candidate = vm_read64(job);
        const u32 size = vm_read32(job + 8) >> 16;
        if (candidate == raw && size == size_qw) continue;
        if (other) {
            if (candidate != other || size != other_size) return 0;
            continue;
        }
        static SPURS_JOB_TLS int mixed_enabled = -1;
        if (mixed_enabled < 0) {
            const char* mode = getenv("QUIZTV_MIXED_GEOMETRY");
            mixed_enabled = mode && !strcmp(mode, "1");
        }
        if (!mixed_enabled) return 0;
        if ((image != 34 && image != 39) || (selected && atoi(selected) != 34) ||
            !(extra & (1ull << 39)) || (candidate & 7) != (raw & 7) ||
            raw > UINT32_MAX || !size || size > SPU_LS_SIZE / 16) return 0;
        const u64 ea = candidate & ~7ull;
        if (!ea || ea >= 0x10000000u || ea + (size << 4) > 0x10000000u) return 0;
        const int second = spu_workload_job_image(vm_base + ea, size << 4);
        if (second != (image == 34 ? 39 : 34)) return 0;
        other = candidate;
        other_size = size;
    }
    if (other) {
        static SPURS_JOB_TLS int logged;
        if (!logged) {
            logged = 1;
            fprintf(stderr, "[quiztv-sync] mixed geometry list count=%u workers=%u\n",
                    count, (unsigned)workers);
        }
    }
    /* End mixed geometry list */]=])
    # Commands are appended over END on alternating guarded streams.
    # An idle Run can be late if the busy walker consumed its work.
    tv_replace("        /* A busy walker takes up the pending Run without starting twice. */"
        [=[        /* The state lock protects idle -> running. A running walker owns
         * resume_pc and at_stop until it releases this lock at retirement. */
        if (!s_jobchains[i].running && !s_jobchains[i].restart &&
            !s_jobchains[i].shutdown_requested && s_jobchains[i].at_stop &&
            s_jobchains[i].stop_command == 127 && s_jobchains[i].resume_pc &&
            !jc_native_abi_enabled() &&
            (vm_read64(s_jobchains[i].entry_ea) & 127) == 15 &&
            vm_read64(s_jobchains[i].resume_pc) == 127) {
            static unsigned redundant;
            const unsigned n = ++redundant;
            ReleaseSRWLockExclusive(&s_jobchains_state_lock);
            if (!(n & (n-1)))
                fprintf(stderr, "[quiztv-sync] coalesced idle Run count=%u\n", n);
            return CELL_OK;
        }
        /* A busy walker takes up the pending Run without starting twice. */]=])
    # Stack ABI chains have no native published PC. Sample the current header.
    tv_replace("if (wake_enabled && native_abi)
                spurs_command_wait(vm_base, pc, jc_ea, published_pc, 1);"
        "if (wake_enabled)
                spurs_command_wait(vm_base, pc, jc_ea, native_abi ? published_pc : vm_read64(jc_ea), 1);")
    # LS exchange retains a private spare per worker across jobs. A persistent
    # worker may reuse that allocation across chain submissions too.
    tv_replace("static DWORD WINAPI jc_thread(LPVOID p)"
        "static DWORD tv_walk_chain(LPVOID p, int persistent)")
    tv_replace("    spurs_job_release_thread_context();
    return 0;
}"
        "    if (!persistent) spurs_job_release_thread_context();
    return 0;
}

static DWORD WINAPI jc_thread(LPVOID p) { return tv_walk_chain(p, 0); }
static DWORD WINAPI tv_worker_chain(LPVOID p) { return tv_walk_chain(p, 1); }")
    tv_replace("spurs_chain_worker_submit((unsigned)i, jc_thread)"
        "spurs_chain_worker_submit((unsigned)i, tv_worker_chain)")
elseif(name STREQUAL "spurs_chain_worker.c")
    tv_replace("    ReleaseSRWLockExclusive(&w->lock);
    return 0;"
        "    ReleaseSRWLockExclusive(&w->lock);
    extern void spurs_job_release_thread_context(void);
    spurs_job_release_thread_context();
    return 0;")
elseif(name STREQUAL "rsx_vulkan_backend.c")
    tv_replace("static int vk_begin_common(int full_drain)"
        "static vk_buffer tv_staging[4];
static size_t tv_head[4];
static u64 tv_queued_uploads, tv_queued_snapshots;
static int tv_transfers;

static int vk_begin_common(int full_drain)")
    tv_replace("    s_gpu.has_draw=0;" "    s_gpu.has_draw=0;
    tv_head[s_batch.active_context] = 0;")
    tv_replace("    s_batch.async_ready=1;" [=[    s_batch.async_ready=1;
    const char* transfers = getenv("QUIZTV_BATCH_TRANSFERS");
    tv_transfers = !transfers || strcmp(transfers,"0");]=])
    tv_replace("        vk_destroy_buffer(&s_vk.readback);"
        "        for (u32 i=0; i<4; ++i) vk_destroy_buffer(&tv_staging[i]);
        vk_destroy_buffer(&s_vk.readback);")
    tv_replace("static int vk_eng_upload_region_z(VkImage img,"
        "#include \"${CMAKE_CURRENT_LIST_DIR}/uploads.h\"
static int vk_eng_upload_region_z(VkImage img,")
    tv_replace("    if (tight > row_bytes) tight = row_bytes;"
        "    const int upload = tv_queue_upload(img, layer, mip, x, y, z, w, h, tight, rows, src, row_bytes);
    if (upload) return upload < 0 ? -1 : 0;
    if (tight > row_bytes) tight = row_bytes;")
    tv_replace("    if (vk_begin()) { vk_eng_release(user, hd); return 0; }
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT,
                     reused ?"
        "    const int queued = tv_transfers ? vk_batch_clear_begin() : 0;
    if (queued < 0 || (!queued && vk_begin())) { vk_eng_release(user, hd); return 0; }
    vk_barrier_image(o->im.img, VK_IMAGE_ASPECT_COLOR_BIT,
                     reused ?")
    tv_replace("    if (vk_submit_and_wait()) { vk_eng_release(user, hd); return 0; }
    return hd;
}

static u32 vk_eng_color_snapshot("
        "    if (queued) {
        ++tv_queued_snapshots;
        if (++s_batch.clear_commands >= s_batch.limit && vk_batch_flush_as(8)) return 0;
    } else if (vk_submit_and_wait()) { vk_eng_release(user, hd); return 0; }
    return hd;
}

static u32 vk_eng_color_snapshot(")
    # Pooled objects retain the image and view named by the recorded
    # descriptors. Rewrites issue image barriers, and pool eviction still
    # calls vk_destroy_image which drains the outstanding submissions.
    tv_replace("    if (vk_batch_flush()) return;
    if(s_texture_pool.on && s_eobj[handle].kind==VK_ENG_TEXTURE &&"
        "    const vk_eng_obj* object = &s_eobj[handle];
    const int pooled = tv_transfers && s_batch.async_ready && !s_batch.failed &&
        ((object->kind == VK_ENG_COLOR && object->snapshot) ||
         (s_texture_pool.on && object->kind == VK_ENG_TEXTURE &&
          object->recyclable && object->allocation_bytes &&
          object->allocation_bytes <= VK_TEXTURE_POOL_BYTES));
    if (!pooled && vk_batch_flush()) return;
    if(s_texture_pool.on && s_eobj[handle].kind==VK_ENG_TEXTURE &&")
endif()
