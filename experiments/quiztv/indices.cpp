// The TV binaries contain the Quiz World edge codec at different LS addresses.
// Keep QW's byte-for-byte codec checks, including the two-triangle tables.
#include "native_geometry_job_input.h"
#include <atomic>

static unsigned tv_table(unsigned a, int image) {
    if (a >= 0xd110 && a <= 0xd180) return a + (image == 34 ? 0xec0 : 0xb30);
    unsigned b;
    switch (a) {
        case 0xd690: b = 0xe680; break;
        case 0xd8a0: b = 0xe890; break;
        case 0xd8e0: b = 0xe8b0; break;
        case 0xd8f0: b = 0xe8c0; break;
        case 0xd950: b = 0xe950; break;
        case 0xd980: b = 0xe970; break;
        case 0xd9d0: b = 0xe9d0; break;
        case 0xd9e0: b = 0xea10; break;
        case 0xda30: b = 0xea40; break;
        default: return 0;
    }
    return image == 34 ? b : b - 0x380;
}

#define geometry_table_lsa(a) tv_table(a, c.image_id)
#define BUZZ_GEOMETRY_INDEX_CACHE 1
#include "native_geometry_host_index_job.h"
#undef geometry_table_lsa

extern "C" int tv_decode_indices(spu_context* ctx) {
    using namespace buzz;
    const unsigned image = ctx->image_id;
    const unsigned config = ctx->gpr[3]._u32[0], src = ctx->gpr[4]._u32[0];
    const uint8_t* ls = ctx->ls;
    if ((image != 34 && image != 39) || config > SPU_LS_SIZE-96 || (config & 15) ||
        (src & 15) || src >= config) return 0;
    const unsigned context = 0x3fbc0, desc = 0x3fc00;
    const unsigned count = geometry_job_be16(ls+context+24);
    if (count != (image==34 ? 20u : 15u) ||
        geometry_job_be32(ls+context) != src || geometry_job_be32(ls+desc+48) != 0 ||
        geometry_job_be32(ls+desc+64) != 0) return 0;
    GeometryJobEntry e;
    memcpy(e.config.data(), ls+config, 16);
    e.config[6] = e.config[5]; // TV packs index and skin formats one byte earlier.
    e.vertices = geometry_job_be16(ls+config+8);
    e.index_count = geometry_job_be16(ls+config+10);
    e.io_lsa = src;
    e.io_bytes = geometry_job_be32(ls+desc+20);
    const unsigned size = geometry_job_be32(ls+desc+56);
    if (!e.index_count || e.index_count%3 || size > e.io_bytes ||
        e.io_bytes > SPU_LS_SIZE-src) return 0;
    auto store = [&](unsigned p, unsigned value) {
        uint32_t be = __builtin_bswap32(value);
        memcpy(ctx->ls+p,&be,4);
    };
    if (e.index_flavor()==1 && e.index_count*2<=size) {
        // Already in the interleaved output format. Leave the scratch pointer alone.
        store(config+80,src);
        return 1;
    }
    // The following stage starts after complete groups of eight triangles.
    const unsigned span = ((e.index_count + 23)/24)*48;
    if (span > e.io_bytes || span > config-src || e.index_flavor()!=3) return 0;
    e.input[GeometryJobEntry::indices] = {src,size};
    static thread_local GeometryHostIndexData mesh;
    if (!decode_geometry_host_indices(*ctx,e,mesh) || mesh.maximum_index >= e.vertices)
        return 0;
    for (unsigned i=0; i<mesh.triangles; ++i) for (unsigned j=0; j<3; ++j) {
        const uint16_t value = __builtin_bswap16(mesh.component[j][i]);
        memcpy(ctx->ls+src+i*6+j*2,&value,2);
    }
    store(config+80,src);
    store(config+88,src+span);
    return 3;
}

extern "C" int tv_host_indices(spu_context* ctx) {
    const int format = tv_decode_indices(ctx);
    static thread_local unsigned counts[4] = {};
    const unsigned n = ++counts[format];
    if (n == 1 || !(n & 65535))
        std::fprintf(stderr,"[quiztv-index] image=%u format=%d calls=%u\n",
                     unsigned(ctx->image_id),format,n);
    return format;
}
