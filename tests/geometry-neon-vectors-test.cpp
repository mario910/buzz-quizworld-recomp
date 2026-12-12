#include "../port/geometry_neon_vectors.h"
#include <cassert>
#include <cstdio>
static void check_interleaving_and_subtraction()
{
    const uint32_t first[] = {0, 1, 2, 3, 4, 5, 6, 7};
    const uint32_t second[] = {8, 9, 10, 11, 12, 13, 14, 15};
    const auto a = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(first));
    const auto b = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(second));
    const auto expect = [](__m256i actual, const uint32_t (&expected)[8]) {
        uint32_t output[8];
        _mm256_storeu_si256(reinterpret_cast<__m256i*>(output), actual);
        for (unsigned lane = 0; lane < 8; ++lane)
            assert(output[lane] == expected[lane]);
    };
    expect(_mm256_unpacklo_epi32(a, b), {0, 8, 1, 9, 4, 12, 5, 13});
    expect(_mm256_unpackhi_epi32(a, b), {2, 10, 3, 11, 6, 14, 7, 15});
    expect(_mm256_unpacklo_epi64(a, b), {0, 1, 8, 9, 4, 5, 12, 13});
    expect(_mm256_unpackhi_epi64(a, b), {2, 3, 10, 11, 6, 7, 14, 15});

    for (unsigned control = 0; control < 256; ++control) {
        uint32_t expected[8];
        for (unsigned lane = 0; lane < 8; ++lane) {
            const unsigned selection = lane < 4 ? control & 15 : control >> 4;
            expected[lane] = (selection & 8) ? 0 : (selection & 3) * 4 + lane % 4;
        }
        expect(_mm256_permute2x128_si256(a, b, control), expected);
    }
    const auto difference = _mm256_sub_ps(_mm256_cvtepi32_ps(b), _mm256_cvtepi32_ps(a));
    expect(_mm256_cvttps_epi32(difference), {8, 8, 8, 8, 8, 8, 8, 8});
}

int main(){
 check_interleaving_and_subtraction();
 unsigned rng=0x19387462;auto next=[&](){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
 for(unsigned test=0;test<100000;++test){
  uint32_t a[8],k[8],out[8];for(unsigned i=0;i<8;++i){a[i]=next();k[i]=next();}
  auto av=_mm256_loadu_si256((const __m256i*)a),kv=_mm256_loadu_si256((const __m256i*)k);
  unsigned mask=0;for(unsigned i=0;i<8;++i)mask|=(a[i]>>31)<<i;
  assert(unsigned(_mm256_movemask_ps(_mm256_castsi256_ps(av)))==mask);
  unsigned byte_mask=0;auto* bytes=(const unsigned char*)a;
  for(unsigned i=0;i<32;++i)byte_mask|=unsigned(bytes[i]>>7)<<i;
  assert(unsigned(_mm256_movemask_epi8(av))==byte_mask);
  _mm256_storeu_si256((__m256i*)out,_mm256_permutevar8x32_epi32(av,kv));for(unsigned i=0;i<8;++i)assert(out[i]==a[k[i]&7]);
  _mm256_storeu_si256((__m256i*)out,_mm256_sllv_epi32(av,kv));for(unsigned i=0;i<8;++i)assert(out[i]==(k[i]<32?a[i]<<k[i]:0));
  for(unsigned i=0;i<8;++i)k[i]%=65;kv=_mm256_loadu_si256((const __m256i*)k);
  _mm256_storeu_si256((__m256i*)out,_mm256_srlv_epi32(av,kv));for(unsigned i=0;i<8;++i)assert(out[i]==(k[i]<32?a[i]>>k[i]:0));
  _mm256_storeu_si256((__m256i*)out,_mm256_shuffle_epi8(av,kv));
  auto* x=(unsigned char*)a;auto* idx=(unsigned char*)k;auto* y=(unsigned char*)out;
  for(unsigned i=0;i<32;++i)assert(y[i]==(idx[i]&128?0:x[(i&16)+(idx[i]&15)]));
  // Gathers: word and unaligned byte scales, negative indices, masked lanes.
  static unsigned char table[1024];for(auto& c:table)c=(unsigned char)next();
  const int* base=(const int*)(table+512);
  int32_t gi[8],gm[8];uint32_t src[8],expect[8];
  for(unsigned i=0;i<8;++i){gi[i]=int32_t(next()%250)-125;gm[i]=(next()&1)?-1:0;src[i]=next();}
  auto gv=_mm256_loadu_si256((const __m256i*)gi),mv=_mm256_loadu_si256((const __m256i*)gm),sv=_mm256_loadu_si256((const __m256i*)src);
  for(int scale=1;scale<=4;scale+=3){
   for(unsigned i=0;i<8;++i)memcpy(expect+i,(const char*)base+(int64_t)gi[i]*scale,4);
   _mm256_storeu_si256((__m256i*)out,_mm256_i32gather_epi32(base,gv,scale));for(unsigned i=0;i<8;++i)assert(out[i]==expect[i]);
   _mm256_storeu_si256((__m256i*)out,_mm256_mask_i32gather_epi32(sv,base,gv,mv,scale));
   for(unsigned i=0;i<8;++i)assert(out[i]==(gm[i]<0?expect[i]:src[i]));
  }
 }
 puts("PASS NEON vectors: 100000 randomized masks, cross-half permutations, byte shuffles, variable shifts and gathers");
}
