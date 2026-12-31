#include "texture_key.h"
#include <stdio.h>
#include <stdlib.h>

static uint64_t reference(const unsigned char *p, size_t n) {
    uint64_t h = 1469598103934665603ULL, a[16], w;
    const uint64_t prime = 1099511628211ULL;
    for (unsigned i = 0; i < 16; ++i) a[i] = h ^ i;
    size_t i = 0;
    for (; i < n/128*16; ++i) {
        memcpy(&w,p+8*i,8);
        a[i%16] = (a[i%16] ^ w)*prime;
    }
    for (unsigned k = 0; k < 16; ++k) h = (h ^ a[k])*prime;
    for (; i < n/8; ++i) {
        memcpy(&w,p+8*i,8);
        h = (h ^ w)*prime;
    }
    for (i *= 8; i < n; ++i) h = (h ^ p[i])*prime;
    return h;
}

int main(void) {
    unsigned char data[4096+32];
    for (unsigned i=0; i<sizeof data; ++i) data[i]=(unsigned char)rand();
    for (unsigned n=1; n<=4096; ++n) {
        unsigned char *p=data+(n%32);
        if (reference(p,n)!=tv_texture_key(p,n)) return 1;
    }
    const uint64_t key=tv_texture_key(data,4095);
    for (unsigned i=0; i<4095; ++i) {
        data[i]^=1;
        if (key==tv_texture_key(data,4095)) return 2;
        data[i]^=1;
    }
    puts("Texture key comparisons passed");
}
