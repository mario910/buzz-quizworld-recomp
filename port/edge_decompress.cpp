#include "framework/media/edge_decompress.h"

extern "C" void buzz_edge_stats(unsigned* jobs, unsigned long long* bytes) {
    buzz::media::edge_stats(jobs, bytes);
}

bool buzz_edge_inflate(ppu_context* ctx) {
    return buzz::media::inflate_item<0x00333340u>(ctx);
}
