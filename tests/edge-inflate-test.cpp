#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#ifdef TEST_QUIZTV
#include "../experiments/quiztv/edge_decompress.cpp"
constexpr uint32_t caller=0x004BAE2C, other=0x00333340;
#else
#include "../port/edge_decompress.cpp"
constexpr uint32_t caller=0x00333340, other=0x004BAE2C;
#endif

static uint8_t memory[4096];
extern "C" { uint8_t* vm_base=memory; }
static unsigned signals;
extern "C" int32_t cellSpursEventFlagSet(void* address, uint16_t bits) {
    assert(reinterpret_cast<uintptr_t>(address)==0x500 && bits==0x80);
    ++signals;
    return 0;
}

int main() {
    constexpr uint32_t item=0x100, src=0x200, dst=0x300, counter=0x400;
    ppu_context c{};
    c.gpr[4]=item;
    vm_write32(item,src);
    vm_write32(item+4,dst);
    vm_write32(item+8,3);
    vm_write32(item+12,3);
    vm_write32(item+16,counter);
    vm_write32(item+20,0x500);
    vm_write32(item+24,0x00800000);
    vm_write32(counter,2);
    std::memcpy(memory+src,"abc",3);
    c.lr=other;
    assert(!buzz_edge_inflate(&c) && vm_read32(counter)==2 && !memory[dst]);
    c.lr=caller;
    assert(buzz_edge_inflate(&c) && vm_read32(counter)==1 && !signals);
    assert(!std::memcmp(memory+dst,"abc",3));
    // Raw DEFLATE, one final uncompressed block.
    const uint8_t block[]={1,3,0,252,255,'x','y','z'};
    std::memcpy(memory+src,block,sizeof block);
    vm_write32(item+16,counter|1);
    vm_write32(item+8,sizeof block-1);
    assert(!buzz_edge_inflate(&c) && vm_read32(counter)==1 && !signals);
    vm_write32(item+8,sizeof block);
    assert(buzz_edge_inflate(&c) && !vm_read32(counter) && signals==1);
    assert(!std::memcmp(memory+dst,"xyz",3));
    unsigned jobs;
    unsigned long long bytes;
    buzz_edge_stats(&jobs,&bytes);
    assert(jobs==2 && bytes==6);
}
