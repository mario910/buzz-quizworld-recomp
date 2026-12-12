# The Metal engine owns vertex/constant bytes in its stage arena and uploads
# texture bytes into backend-owned objects before returning from the draw.
# Match the Vulkan source-retirement rule while keeping guest-visible fences.
option(BUZZ_METAL_RETIRE_TEXTURE_SOURCES "Release staged RSX texture inputs without fencing Metal" OFF)
set(metal_sdk_dir "${PS3RECOMP_DIR}/libs/video")
set(metal_sdk "${metal_sdk_dir}/rsx_metal_backend.m")
set(metal_port "${CMAKE_CURRENT_BINARY_DIR}/buzz_rsx_metal_backend.m")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${metal_sdk}")
file(READ "${metal_sdk}" metal_source)
set(metal_flush [=[
static void eng_submit_and_wait(void* user, u32 reason)
{
    (void)user;
    s_ft_flush_reason = reason;
    eng_encode_and_commit(nil);
}
]=])
set(metal_retire [=[
static void eng_submit_and_wait(void* user, u32 reason)
{
    (void)user;
    static int retire_texture_sources = -1;
    if (retire_texture_sources < 0) {
        const char* setting = getenv("BUZZ_METAL_RETIRE_TEXTURE_LABELS");
        retire_texture_sources = setting ? strcmp(setting, "1") == 0 : BUZZ_METAL_RETIRE_TEXTURE_SOURCES;
    }
    /* A texture-read release only frees guest input. Pending records keep
     * their private staged bytes and immutable texture objects. Other labels,
     * guest references, reports and readbacks still fence the Metal queue. */
    if (reason == RSX_BE_FLUSH_TEXTURE_LABEL && retire_texture_sources &&
        !s_eng_encoding_failed && !s_eng_dropped)
        return;
    s_ft_flush_reason = reason;
    eng_encode_and_commit(nil);
}
]=])
string(FIND "${metal_source}" "${metal_flush}" metal_flush_location)
if(metal_flush_location EQUAL -1)
    message(FATAL_ERROR "Metal source retirement no longer matches the pinned SDK")
endif()
string(REPLACE "${metal_flush}" "${metal_retire}" metal_source "${metal_source}")
# Metal's analogue of Vulkan draw-state reuse is scoped to one render encoder.
# The stage buffer, texture objects and sampler slots are stable for that pass.
function(buzz_metal_replace old new)
    string(FIND "${metal_source}" "${old}" location)
    if(location EQUAL -1)
        message(FATAL_ERROR "Metal draw-state adapter no longer matches the pinned SDK: ${old}")
    endif()
    string(REPLACE "${old}" "${new}" updated "${metal_source}")
    set(metal_source "${updated}" PARENT_SCOPE)
endfunction()

buzz_metal_replace([=[
static void eng_encode_draw(id<MTLRenderCommandEncoder> enc, const EngRecord* r,
                            id<MTLBuffer> stage)
{
    if (!r->pipeline || r->pipeline > s_eng_pipe_count) { s_eng_encoding_failed = 1; return; }
    const EngPipeline* p = &s_eng_pipe[r->pipeline - 1];
    if (!p->pso) { s_eng_encoding_failed = 1; return; }
    [enc setRenderPipelineState:p->pso];
    [enc setDepthStencilState:p->ds];
    [enc setCullMode:p->cull];
    [enc setFrontFacingWinding:p->winding];
    [enc setDepthClipMode:p->clip];
    [enc setStencilReferenceValue:r->stencil_ref];
    [enc setDepthBias:r->depth_bias slopeScale:r->depth_slope clamp:0.0f];
    MTLViewport vp = { r->vp[0], r->vp[1], r->vp[2], r->vp[3], 0.0, 1.0 };
    [enc setViewport:vp];
    if (r->sc[2] && r->sc[3])
        [enc setScissorRect:(MTLScissorRect){ r->sc[0], r->sc[1], r->sc[2], r->sc[3] }];
    [enc setVertexBuffer:stage offset:r->vb_off atIndex:MTL_VB_INDEX];
    if (r->vs_cb_bytes) [enc setVertexBuffer:stage offset:r->vs_cb_off atIndex:0];
    if (r->ps_cb_bytes) [enc setFragmentBuffer:stage offset:r->ps_cb_off atIndex:1];
    for (u32 u = 0; u < RSX_BE_MAX_TEXTURES; u++) {
        id<MTLTexture> t = eng_obj(r->tex[u]);
        [enc setFragmentTexture:(t ? t : s_null_tex) atIndex:(NSUInteger)u];
        [enc setFragmentSamplerState:(r->samp[u] >= 0 ? s_eng_samp[r->samp[u]].samp
                                                      : s_default_sampler)
                             atIndex:(NSUInteger)u];
    }
    for (u32 u = 0; u < RSX_BE_MAX_VERTEX_TEXTURES; u++) {
        id<MTLTexture> t = eng_obj(r->vtex[u]);
        [enc setVertexTexture:(t ? t : s_null_tex) atIndex:MTL_VTEX_INDEX(u)];
        [enc setVertexSamplerState:(r->vsamp[u] >= 0 ? s_eng_samp[r->vsamp[u]].samp
                                                     : s_default_sampler)
                           atIndex:MTL_VSAMP_INDEX(u)];
    }
]=] [=[
static int eng_encode_draw(id<MTLRenderCommandEncoder> enc, const EngRecord* r,
                           id<MTLBuffer> stage, const EngRecord* previous)
{
    if (!r->pipeline || r->pipeline > s_eng_pipe_count) { s_eng_encoding_failed = 1; return 0; }
    const EngPipeline* p = &s_eng_pipe[r->pipeline - 1];
    if (!p->pso) { s_eng_encoding_failed = 1; return 0; }
    if (!previous || previous->pipeline != r->pipeline) {
        [enc setRenderPipelineState:p->pso];
        [enc setDepthStencilState:p->ds];
        [enc setCullMode:p->cull];
        [enc setFrontFacingWinding:p->winding];
        [enc setDepthClipMode:p->clip];
    }
    if (!previous || previous->depth_bias != r->depth_bias || previous->depth_slope != r->depth_slope)
        [enc setDepthBias:r->depth_bias slopeScale:r->depth_slope clamp:0.0f];
    if (!previous || previous->stencil_ref != r->stencil_ref)
        [enc setStencilReferenceValue:r->stencil_ref];
    if (!previous || memcmp(previous->vp, r->vp, sizeof r->vp) != 0) {
        MTLViewport vp = { r->vp[0], r->vp[1], r->vp[2], r->vp[3], 0.0, 1.0 };
        [enc setViewport:vp];
    }
    if (r->sc[2] && r->sc[3] && (!previous || memcmp(previous->sc, r->sc, sizeof r->sc) != 0))
        [enc setScissorRect:(MTLScissorRect){ r->sc[0], r->sc[1], r->sc[2], r->sc[3] }];
    if (!previous || previous->vb_off != r->vb_off)
        [enc setVertexBuffer:stage offset:r->vb_off atIndex:MTL_VB_INDEX];
    if (r->vs_cb_bytes && (!previous || !previous->vs_cb_bytes || previous->vs_cb_off != r->vs_cb_off))
        [enc setVertexBuffer:stage offset:r->vs_cb_off atIndex:0];
    if (r->ps_cb_bytes && (!previous || !previous->ps_cb_bytes || previous->ps_cb_off != r->ps_cb_off))
        [enc setFragmentBuffer:stage offset:r->ps_cb_off atIndex:1];
    for (u32 u = 0; u < RSX_BE_MAX_TEXTURES; u++) {
        if (!previous || previous->tex[u] != r->tex[u]) {
            id<MTLTexture> t = eng_obj(r->tex[u]);
            [enc setFragmentTexture:(t ? t : s_null_tex) atIndex:(NSUInteger)u];
        }
        if (!previous || previous->samp[u] != r->samp[u])
            [enc setFragmentSamplerState:(r->samp[u] >= 0 ? s_eng_samp[r->samp[u]].samp
                                                          : s_default_sampler)
                                 atIndex:(NSUInteger)u];
    }
    for (u32 u = 0; u < RSX_BE_MAX_VERTEX_TEXTURES; u++) {
        if (!previous || previous->vtex[u] != r->vtex[u]) {
            id<MTLTexture> t = eng_obj(r->vtex[u]);
            [enc setVertexTexture:(t ? t : s_null_tex) atIndex:MTL_VTEX_INDEX(u)];
        }
        if (!previous || previous->vsamp[u] != r->vsamp[u])
            [enc setVertexSamplerState:(r->vsamp[u] >= 0 ? s_eng_samp[r->vsamp[u]].samp
                                                         : s_default_sampler)
                               atIndex:MTL_VSAMP_INDEX(u)];
    }
]=])
buzz_metal_replace([=[
                vertexStart:0 vertexCount:r->vertex_count];
}
]=] [=[
                vertexStart:0 vertexCount:r->vertex_count];
    return 1;
}
]=])
buzz_metal_replace([=[
        s_ft_passes++;
        while (i < s_eng_rec_count && s_eng_rec[i].kind == ENG_REC_DRAW &&
]=] [=[
        s_ft_passes++;
        const EngRecord* previous = NULL;
        static int cache_draw_state = -1;
        if (cache_draw_state < 0) {
            const char* setting = getenv("BUZZ_METAL_DRAW_STATE_CACHE");
            cache_draw_state = setting && strcmp(setting, "1") == 0;
        }
        while (i < s_eng_rec_count && s_eng_rec[i].kind == ENG_REC_DRAW &&
]=])
buzz_metal_replace("            eng_encode_draw(enc, &s_eng_rec[i], stage);"
                   "            if (eng_encode_draw(enc, &s_eng_rec[i], stage, previous) && cache_draw_state)
                previous = &s_eng_rec[i];")
buzz_metal_replace("static id<MTLFunction> eng_function(const char* hlsl, int stage,"
                   "#include \"metal_prewarm.h\"
static id<MTLFunction> eng_function(const char* hlsl, int stage,")
buzz_metal_replace([=[
    dump_shader(name, hlsl);
    if (rsx_hlsl_to_msl(hlsl, stage, s_msl, sizeof s_msl, s_log, sizeof s_log) != 0) {
]=] [=[
    dump_shader(name, hlsl);
    NSData* input = buzz_ready ? buzz_warm_key(hlsl, stage) : nil;
    if (input) fn = buzz_warm_take(input, s_dev);
    if (fn) {
        // The exact stage and source were already translated and compiled.
    } else if (rsx_hlsl_to_msl(hlsl, stage, s_msl, sizeof s_msl, s_log, sizeof s_log) != 0) {
]=])
buzz_metal_replace([=[
        fn = compile_guest_function(s_msl, name);
    }
    s_eng_func[s_eng_func_count].hash = hash;
]=] [=[
        fn = compile_guest_function(s_msl, name);
        if (fn) {
            buzz_warm_start(s_dev);
            if (!input && buzz_ready) input = buzz_warm_key(hlsl, stage);
            if (input) buzz_warm_store(input);
        }
    }
    s_eng_func[s_eng_func_count].hash = hash;
]=])
file(CONFIGURE OUTPUT "${metal_port}" CONTENT "${metal_source}" @ONLY)
get_target_property(metal_runtime_sources ps3recomp_runtime SOURCES)
list(REMOVE_ITEM metal_runtime_sources "${metal_sdk}")
set_property(TARGET ps3recomp_runtime PROPERTY SOURCES "${metal_runtime_sources}")
target_sources(ps3recomp_runtime PRIVATE "${metal_port}")
set_source_files_properties("${metal_port}" TARGET_DIRECTORY ps3recomp_runtime PROPERTIES
    COMPILE_OPTIONS "-fobjc-arc" INCLUDE_DIRECTORIES "${metal_sdk_dir};${CMAKE_CURRENT_SOURCE_DIR}")
set_property(SOURCE "${metal_port}" TARGET_DIRECTORY ps3recomp_runtime APPEND
    PROPERTY COMPILE_DEFINITIONS "BUZZ_METAL_RETIRE_TEXTURE_SOURCES=$<BOOL:${BUZZ_METAL_RETIRE_TEXTURE_SOURCES}>")
