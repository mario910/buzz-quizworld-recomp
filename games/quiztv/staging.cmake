# Stage packed TV input lists once. The SDK's lazy path already clears
# alignment tails, but its deferred clear requires a host-only job. Finish
# that clear before any TV instruction to preserve arbitrary scratch reads.
tv_replace("    if (lazy_zero)
        memset(ls + size_bin, 0, io_ls - size_bin);" [=[    extern int tv_geometry_driver;
    const int tv_pack = tv_geometry_driver && ls_zero == 1 && !n_cache &&
        ((image_id == 34 && n_dma == 20) || (image_id == 39 && n_dma == 15)) &&
        io_ls >= size_bin && io_ls < zero_end && p <= SPU_LS_SIZE;
    if (lazy_zero || tv_pack)
        memset(ls + size_bin, 0, io_ls - size_bin);]=])
tv_replace("        if (lazy_zero && (sz & 15u))" "        if ((lazy_zero || (tv_pack && io_cur + sz < zero_end)) && (sz & 15u))")
tv_replace("    if (lazy_zero) {
        const uint32_t region_end = zero_end;" [=[    if (tv_pack) {
        if (io_cur < zero_end) memset(ls + io_cur, 0, zero_end - io_cur);
        static _Thread_local unsigned staged;
        const unsigned bit = image_id == 34 ? 1 : 2;
        if (!(staged & bit)) {
            staged |= bit;
            fprintf(stderr, "[quiztv-sync] packed inputs image=%d count=%u\n",image_id,n_dma);
        }
    } else if (lazy_zero) {
        const uint32_t region_end = zero_end;]=])
if(music_fp)
    # Music has a different image map. Only pack geometry inputs whose
    # DMA list fits the descriptor. The copy loop clears every gap and
    # the unused tail before entering the job.
    tv_replace("((image_id == 34 && n_dma == 20) || (image_id == 39 && n_dma == 15))"
        "(image_id == 37 && n_dma && JH_SIZE + 8u*n_dma <= (job_desc_size ? job_desc_size : 256u))")
endif()
