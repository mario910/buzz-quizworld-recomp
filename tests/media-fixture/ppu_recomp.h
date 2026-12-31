#pragma once
#include <stdint.h>
struct ppu_context {
    uint64_t lr, gpr[32];
};
extern "C" uint8_t* vm_base;
inline uint16_t vm_read16(uint32_t p) {
    return uint16_t(vm_base[p] << 8 | vm_base[p+1]);
}
inline uint32_t vm_read32(uint32_t p) {
    return uint32_t(vm_read16(p)) << 16 | vm_read16(p+2);
}
inline void vm_write32(uint32_t p, uint32_t word) {
    for (unsigned i=0; i<4; ++i) vm_base[p+i] = uint8_t(word >> (24-8*i));
}
