# The Sofdec consumer uses the same row strides and packing as Quiz World,
# with relocated shuffle tables. Keep each game's original final iteration.
function(tv_video)
    if(brain_fp)
        if(BUZZ_FAMILY STREQUAL "brainuk-100")
            set(image spu_0006_at_006AB600)
            set(expected f08afd3b8a4596e2311eb18b309535915384578cedf19a4b881ade1b19c7cf84)
        else()
            set(image spu_0006_at_006ABE00)
            set(expected 32c311fa7b2baeff9d79e7dc6c6379b94f9f80cc39399b9ce749c48f8b5d661e)
        endif()
        set(pc 00008708)
        set(delta 0x20)
    else()
        set(image spu_0006_at_006A9280)
        set(expected cc841e69487ef7d6651db6e454ccaffba6c305c6ad2c2504e997e3909f45e11b)
        set(pc 00008748)
        set(delta 0x170)
    endif()
    set(dir "${SPU_DIR}/${image}")
    set(source "${dir}/spu_recomp.c")
    set(simd "${root}/port/native_image7_simd.h")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}" "${simd}")
    file(SHA256 "${source}" digest)
    if(NOT digest STREQUAL expected)
        message(FATAL_ERROR "Review ${image} video loop before using SIMD")
    endif()
    file(READ "${source}" body)
    set(fn "${image}_spu_func_${pc}")
    tv_replace("void ${fn}(spu_context* ctx) {" "extern int buzz_image7_mode;
extern void buzz_image7_run(spu_context*, void (*)(spu_context*), void (*)(spu_context*));
extern void tv_convert_video(spu_context*);
void tv_video_reference(spu_context*);
void ${fn}(spu_context* ctx) {
    if (!buzz_image7_mode) tv_video_reference(ctx);
    else buzz_image7_run(ctx, tv_video_reference, tv_convert_video);
}
void tv_video_reference(spu_context* ctx) {")
    set(output "${CMAKE_BINARY_DIR}/quiztv_video.c")
    file(CONFIGURE OUTPUT "${output}" CONTENT "${body}" @ONLY)
    set_source_files_properties("${source}" PROPERTIES HEADER_FILE_ONLY TRUE)
    foreach(prop IN ITEMS COMPILE_OPTIONS COMPILE_DEFINITIONS INCLUDE_DIRECTORIES)
        get_property(value SOURCE "${source}" PROPERTY ${prop})
        set_property(SOURCE "${output}" PROPERTY ${prop} "${value}")
    endforeach()
    set_property(SOURCE "${output}" APPEND PROPERTY INCLUDE_DIRECTORIES "${dir}")
    file(READ "${simd}" body)
    # TV loads the Y offset into r101 and the Y coefficient into r102.
    # Check that permutation without altering the registers for the last row.
    tv_replace("    if (memcmp(&c->gpr[100], update_layout ? update_registers : registers, sizeof registers)) return false;"
        "    for (unsigned i = 0; i < 7; ++i) {
        const unsigned slot = i == 1 ? 2 : i == 2 ? 1 : i;
        if (memcmp(&c->gpr[100 + slot], registers[i], 16)) return false;
    }")
    tv_replace("c->ls + table_addresses[i]" "c->ls + table_addresses[i] + ${delta}")
    tv_replace("{0xc9b0, 0xcc30 - 0xc9b0}" "{0xc9b0 + ${delta}, 0xcc30 - 0xc9b0}")
    string(REPLACE "buzz_image7_8638_native" "tv_video_reference" body "${body}")
    file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/tv_video_simd.h" CONTENT "${body}" @ONLY)
    set(adapter "${CMAKE_CURRENT_LIST_DIR}/video.cpp")
    set(driver "${root}/port/native_image7.cpp")
    target_sources(${PORT_TARGET} PRIVATE "${output}" "${adapter}" "${driver}")
    set_source_files_properties("${adapter}" "${driver}" PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR};${root}/port;${root}/ps3recomp/runtime/spu"
        COMPILE_OPTIONS "-mavx2;-mfma;-ffp-contract=off" COMPILE_DEFINITIONS "SPU_LS_DEBUG_HOOKS=0")
endfunction()
tv_video()
