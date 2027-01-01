// The TV binaries contain the Quiz World edge codec at different LS addresses.
// Keep QW's byte-for-byte codec checks, including the two-triangle tables.
#include "framework/geometry/native_geometry_job_input.h"
#include <atomic>

static unsigned tv_table(unsigned a, int image) {
#ifdef BUZZ_BRAIN_EDGE
    if (a >= 0xd110 && a <= 0xd180) return a + (image == 34 ? 0x8f0 : 0x530);
#else
    if (a >= 0xd110 && a <= 0xd180) return a + (image == 34 ? 0xec0 : 0xb30);
#endif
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
#ifdef BUZZ_BRAIN_EDGE
    b -= 0x600;
#endif
    return image == 34 ? b : b - 0x380;
}

#define BUZZ_GEOMETRY_INDEX_CACHE 1
#include "framework/geometry/native_geometry_host_index_job.h"

static int decode(spu_context* ctx, buzz::GeometryHostIndexData& mesh, bool publish) {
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
        if (publish) store(config+80,src);
        return 1;
    }
    // The following stage starts after complete groups of eight triangles.
    const unsigned span = ((e.index_count + 23)/24)*48;
    if (span > e.io_bytes || span > config-src || e.index_flavor()!=3) return 0;
    e.input[GeometryJobEntry::indices] = {src,size};

    if (!decode_geometry_host_indices<tv_table>(*ctx,e,mesh) || mesh.maximum_index >= e.vertices)
        return 0;
    if (!publish) return 3;
    for (unsigned i=0; i<mesh.triangles; ++i) for (unsigned j=0; j<3; ++j) {
        const uint16_t value = __builtin_bswap16(mesh.component[j][i]);
        memcpy(ctx->ls+src+i*6+j*2,&value,2);
    }
    store(config+80,src);
    store(config+88,src+span);
    return 3;
}

extern "C" int tv_decode_indices(spu_context* ctx) {
    static thread_local buzz::GeometryHostIndexData mesh;
    return decode(ctx,mesh,true);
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

#include "spu_helpers.h"
#include "framework/geometry/native_stagef_avx2.h"
#define BUZZ_GEOMETRY_CULL_COMPACT 1
#define BUZZ_GEOMETRY_SCALAR_GATHER 1
#include "framework/geometry/native_geometry_host_cull_job.h"

extern "C" int tv_locals;
namespace {
struct CullWork {
    buzz::GeometryHostIndexData mesh;
    buzz::GeometryHostClipData clip;
    spu_context* pending = nullptr;
    unsigned src, mode, flip, dest;
};
thread_local CullWork work;
}

extern "C" int tv_cull(spu_context* ctx, const u128* r) {
    using namespace buzz;
#ifdef BUZZ_BRAIN_EDGE
    // Live registers at the projection loop, indexed by the shared kernel ABI.
    // Position, viewport, clip limits and stream pointers are all job-local.
    u128 mapped[86]{};
    constexpr unsigned binding[] = {
        0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,0,0,0,0,0, 0,0,0,0,0,
        71,72,70,68,67,64,32,0,73,69,74,75,0,38,0,
        29,27,28,0,0,33,0,0,0,0,40,0,0,0,0,0,0,0,49,50,
        62,65,0,66,53,52,54,55,57,56,60,59,61,0,63,0,0,0,0,0,
        81,0,0,84,85
    };
    for (unsigned i=0;i<sizeof(binding)/sizeof(*binding);++i)
        if (binding[i]) mapped[i]=r[binding[i]];
    r=mapped;
#endif
    auto reg = [&](unsigned i){return r[i]._u32[0];};
    auto& w=work;
    w.pending=nullptr;
    const unsigned cfg=reg(38), span=0u-reg(40);
    if (cfg>SPU_LS_SIZE-320 || (cfg&15) || !span || span>4096*16 || (span&63) ||
        reg(45)!=reg(40)-192 || reg(59)!=64 || reg(58)<span+128 || reg(58)>SPU_LS_SIZE ||
        (reg(58)&15) || reg(80)<1 || reg(80)>3) return 0;
    const auto* ls=ctx->ls;
    // The setup adds 128 bytes of software lookahead to the end pointer.
    const bool replay = r==ctx->gpr;
    const unsigned src=replay ? geometry_job_be32(ls+cfg+80) : ctx->gpr[4]._u32[0];
    const unsigned base=reg(58)-span-128;
    const unsigned n=geometry_job_be16(ls+cfg+8), count=geometry_job_be16(ls+cfg+10);
    if (!n || ((n+3)&~3u)*16!=span || !count || count%3 || src>SPU_LS_SIZE-2*count ||
        (src&15) || (ls[cfg]&16) || ls[cfg+288]==5) return 0;
    auto& mesh=w.mesh;
    const int format=replay ? 1 : decode(ctx,mesh,false);
    if (!format) return 0;
    if (format==1) {
        mesh.triangles=count/3;
        for (unsigned i=0;i<count;++i) {
            unsigned index=geometry_job_be16(ls+src+i*2);
            if(index>=n) return 0;
            mesh.component[i%3][i/3]=index;
        }
        for(unsigned i=mesh.triangles;i<((mesh.triangles+7)&~7u);++i)
            for(auto& col:mesh.component) col[i]=0;
    }

    // TV applies viewport scale and bias after the perspective divide.
    // Keep that order, including the SPU reciprocal refinement and RTZ.
    auto k = [&](unsigned i){return v8_set(reg(i));};
    for(unsigned i=0;i<n;i+=8) {
        const unsigned p=base+16*i, q=i+4<n ? p+64 : p;
        v8 a=v8_ld2(ls,p,q), b=v8_ld2(ls,p+16,q+16);
        v8 c=v8_ld2(ls,p+32,q+32), d=v8_ld2(ls,p+48,q+48);
        v8 ab=_mm256_unpacklo_epi32(a,b), cd=_mm256_unpacklo_epi32(c,d);
        v8 x=_mm256_unpacklo_epi64(ab,cd), y=_mm256_unpackhi_epi64(ab,cd);
        v8 z=_mm256_unpacklo_epi64(_mm256_unpackhi_epi32(a,b),_mm256_unpackhi_epi32(c,d));
        auto row=[&](unsigned u,unsigned v,unsigned t,unsigned h) {
            return v8_fma(z,k(t),v8_fma(y,k(v),v8_fma(x,k(u),k(h))));
        };
        v8 den=row(28,29,63,34), sign=_mm256_and_si256(den,k(74));
        v8 est=v8_fi(den,v8_frest(den));
        v8 inv=v8_fma(v8_fnms(est,den,k(83)),est,est);
        auto viewport=[&](v8 value,unsigned scale,unsigned bias) {
            return v8_fma(_mm256_xor_si256(sign,v8_fm(value,inv)),k(scale),k(bias));
        };
        v8 px=viewport(row(72,68,66,61),33,25);
        v8 py=viewport(row(70,69,64,30),26,27);
        v8 pz=v8_fma(v8_fm(row(71,67,65,60),inv),k(36),k(35));
        auto flags=[&](v8 value,unsigned axis,unsigned low,unsigned high) {
            return _mm256_or_si256(
                _mm256_and_si256(v8_fcgt(v8_set(r[42]._u32[axis]),value),v8_set(low<<24)),
                _mm256_and_si256(v8_fcgt(value,v8_set(r[41]._u32[axis])),v8_set(high<<24)));
        };
        v8 mask=_mm256_or_si256(flags(px,0,64,16),
            _mm256_or_si256(flags(py,1,32,8),flags(pz,2,128,4)));
        v8 xy=_mm256_or_si256(_mm256_slli_epi32(_mm256_and_si256(v8_cflts3(px),k(50)),16),
            _mm256_and_si256(v8_cflts3(py),v8_set(reg(50)&65535)));
        xy=_mm256_or_si256(_mm256_andnot_si256(k(74),xy),_mm256_and_si256(k(74),v8_fcgt(den,k(84))));
        const v8 columns[]={px,py,mask,xy};
        for(unsigned j=0;j<4;++j)
            _mm256_store_si256(reinterpret_cast<v8*>(w.clip.component[j]+i),columns[j]);
    }
    w.clip.vertices=n;
    w.src=src; w.dest=reg(31)-span;
    w.mode=reg(80)!=1;
    w.flip=reg(80)==2 ? 0 : 0x80000000u;
    const unsigned orientation=ls[cfg+5]>>4;
    GeometryHostCullParameters params;
    params.mode=w.mode ? 2 : 1;
    params.winding=w.flip ^ (orientation==0 || orientation==2 ? 0x80000000u : 0);
    compact_geometry_host_triangles(params,w.clip,mesh,nullptr,nullptr,false);
    if(tv_locals==2) {
        w.pending=ctx;
        return 0;
    }
    for(unsigned i=0;i<mesh.triangles;++i) for(unsigned j=0;j<3;++j) {
        const uint16_t value=__builtin_bswap16(mesh.component[j][i]);
        memcpy(ctx->ls+src+i*6+j*2,&value,2);
    }
    // Only the compacted stream, its aligned end and the live index count
    // survive into allocation and vertex packing.
    auto store = [&](unsigned p, unsigned value) {
        uint32_t be = __builtin_bswap32(value);
        memcpy(ctx->ls+p,&be,4);
    };
    store(cfg+80,src);
    store(cfg+88,src+((mesh.triangles*6+15)&~15u));
    store(cfg+312,mesh.triangles*3);
    ctx->gpr[3]=spu_il(mesh.triangles*3);
    static thread_local unsigned totals[4];
    auto& calls=totals[format];
    if(++calls==1 || !(calls&65535)) fprintf(stderr,"[tv-cull] image=%d format=%d calls=%u\n",ctx->image_id,format,calls);
    return 1;
}
extern "C" void tv_check_cull(spu_context* ctx) {
    auto& w=work;
    if(w.pending!=ctx) return;
    w.pending=nullptr;
    unsigned count=ctx->gpr[47]._u32[0];
    bool same=count==w.mesh.triangles;
    if(w.dest>SPU_LS_SIZE-w.clip.vertices*16) abort();
    for(unsigned i=0;i<w.clip.vertices;++i)
        for(unsigned j=0;j<4;++j) {
            unsigned actual=buzz::geometry_job_be32(ctx->ls+w.dest+i*16+4*j);
            if(actual!=w.clip.component[j][i]) {
                same=false;
                static thread_local unsigned diff[4];
                if(++diff[j]<4) fprintf(stderr,"[tv-proj] diff %u i=%u got=%x expected=%x\n",j,i,w.clip.component[j][i],actual);
            }
        }
    for(unsigned i=0;same && i<count*3;i++)
        same=buzz::geometry_job_be16(ctx->ls+w.src+i*2)==w.mesh.component[i%3][i/3];
    static thread_local unsigned checks,errors;
    unsigned k=same ? ++checks : ++errors;
    if(k<8 || !(k&4095))
        fprintf(stderr,"[tv-cull] %s image=%d checks=%u errors=%u mode=%x flip=%x got=%u expected=%u first=%x,%x,%x,%x\n",
            same?"ok":"FAIL",ctx->image_id,checks,errors,w.mode,w.flip,w.mesh.triangles,count,w.clip.component[0][0],w.clip.component[1][0],w.clip.component[2][0],w.clip.component[3][0]);
    if(!same) abort();
}
