// Offline integration, run as the child of tests/test_rpcn.py.
#include "../port/rpcn_bridge.cpp"
#include <atomic>
extern "C" void np_psnr_setup(const char*, const char*) {}
#include <map>

uint8_t* vm_base = nullptr;
uint32_t ppu_vm_size = 0x100000;
extern "C" uint32_t (vm_read32)(uint64_t a) { return buzz_rpcn::be({vm_base+a,4}); }
extern "C" uint64_t (vm_read64)(uint64_t a) { return uint64_t(vm_read32(a))<<32 | vm_read32(a+4); }
extern "C" void (vm_write32)(uint64_t a,uint32_t v) {
    for (unsigned i=0;i<4;i++) vm_base[a+i]=uint8_t(v>>(24-i*8));
}
extern "C" void (vm_write64)(uint64_t a,uint64_t v) {
    vm_write32(a,uint32_t(v>>32)); vm_write32(a+4,uint32_t(v));
}
vm_stack_alloc g_vm_stack_alloc{0x10000,0x100000};
static std::map<uint32_t,void(*)(ppu_context*)> handlers;
static std::atomic<uint32_t> event{}, result{};
extern "C" uint32_t sys_net_bnet_gethostbyname(const char*) { return 0; }
extern "C" void ps3_hle_register_ctx(uint32_t nid,const char*,void(*fn)(ppu_context*)) {
    handlers[nid] = fn;
}
extern "C" s32 sceNpManagerGetStatus(s32*) { return 0; }
extern "C" s32 cellSysutilQueueGuestCallbackArgs(u32 fn,const u64 args[8]) {
    if (fn!=99 || args[2]!=123) return -1;
    result = uint32_t(args[1]);
    event = uint32_t(args[0]);
    return 0;
}
static uint8_t packet[128], origin[16];
static unsigned packet_size;
extern "C" int32_t sys_net_bnet_getsockname(int32_t,sys_net_sockaddr* dst,uint32_t*) {
    vm_write32(uintptr_t(dst),0x1002bbee);
    vm_write32(uintptr_t(dst)+4,0);
    return 0;
}
extern "C" int32_t sys_net_bnet_sendto(int32_t,const void* src,uint32_t n,int32_t,const sys_net_sockaddr* to,uint32_t) {
    if (n>sizeof(packet) || vm_read32(uintptr_t(to)+4)!=0x7f000001) return -1;
    memcpy(origin,vm_base+uintptr_t(to),16);
    memcpy(packet,vm_base+uintptr_t(src),n);
    return packet_size=n;
}
extern "C" int32_t sys_net_bnet_recvfrom(int32_t,void* dst,uint32_t n,int32_t,sys_net_sockaddr* from,uint32_t*) {
    if (n<packet_size) return -1;
    memcpy(vm_base+uintptr_t(from),origin,16);
    memcpy(vm_base+uintptr_t(dst),packet,packet_size);
    return packet_size;
}
int main() {
#ifdef _WIN32
    vm_base = static_cast<uint8_t*>(VirtualAlloc(nullptr,0x100000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
#else
    vm_base = static_cast<uint8_t*>(mmap(nullptr,0x100000,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0));
#endif
    buzz_rpcn_register_dns();
    if (!buzz_rpcn_init() || handlers.size()!=16) return 1;
    ppu_context cpu{};
    auto call = [&](uint32_t nid,uint32_t a,uint32_t b=0) -> uint32_t {
        cpu.gpr[3]=a; cpu.gpr[4]=b;
        handlers.at(nid)(&cpu);
        return uint32_t(cpu.gpr[3]);
    };
    constexpr uint32_t buf=0x50000, out=0x51000;
    if (call(ps3_compute_nid("sceNpBasicRegisterContextSensitiveHandler"),buf,42)) return 21;
    for (int i=0;i<200;++i) {
        if (call(ps3_compute_nid("sceNpBasicGetFriendListEntryCount"),buf)) return 22;
        if (vm_read32(buf)==1) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    cpu.gpr[5]=buf+8; cpu.gpr[6]=buf+4;
    vm_write32(buf+4,128);
    if (call(ps3_compute_nid("sceNpBasicGetEvent"),buf,out) || vm_read32(buf)!=1 ||
        vm_read32(buf+4)!=6 || memcmp(vm_base+buf+8,"online",6) ||
        memcmp(vm_base+out,"Friend",7) || memcmp(vm_base+out+36,"Friend",7)) return 23;
    if (call(ps3_compute_nid("sceNpBasicGetEvent"),buf,out)!=0x8002a66a) return 24;
    if (call(ps3_compute_nid("sceNpBasicUnregisterHandler"),0)) return 25;
    constexpr char q[]="\xab\x12\x01\0\0\1\0\0\0\0\0\0\7Buzzps3\6online\4scee\3com\0\0\1\0\1";
    memcpy(vm_base+buf,q,sizeof(q)-1);
    auto query=buzz_rpcn::Bytes{vm_base+buf,sizeof(q)-1};
    for(size_t n=0;n<query.size();++n) if (buzz_rpcn::question(query.first(n))) return 16;
    vm_base[buf+13]='z';
    if (buzz_rpcn::question(query)) return 17;
    vm_base[buf+13]='B';
    vm_write32(out,0x10020035); vm_write32(out+4,0x08080808);
    cpu.gpr[5]=query.size(); cpu.gpr[7]=out; cpu.gpr[8]=16;
    if (call(ps3_compute_nid("sendto"),3,buf)!=query.size()) return 18;
    cpu.gpr[5]=128; cpu.gpr[8]=out+16;
    if (call(ps3_compute_nid("recvfrom"),3,buf)!=query.size()+16 ||
        vm_read32(buf)!=0xab128180 || vm_read32(buf+4)!=0x10001 ||
        vm_read32(buf+query.size()+12)!=0xc000022a ||
        vm_read32(out)!=0x10020035 || vm_read32(out+4)!=0x08080808) return 19;
    strcpy(reinterpret_cast<char*>(vm_base+buf),"buzzps3.online.scee.com");
    auto host = call(0x71f4c717,buf);
    if (!host || vm_read32(vm_read32(vm_read32(host+16)))!=0xc000022a) return 2;
    if (call(0xa7bff757,buf) || vm_read32(buf)!=3) return 3;
    if (call(0xe7dcd3b4,99,123) || event!=3) return 4;
    if (call(0xbdc07fd5,buf) || vm_read64(buf)<60000000000000000ull) return 5;
    strcpy(reinterpret_cast<char*>(vm_base+buf),"EP9000-BCES00440_00");
    cpu.gpr[5]=buf; cpu.gpr[6]=out; cpu.gpr[7]=1025;
    if (call(0x8297f1ec,1)!=SCE_NP_AUTH_EINVALID_ARGUMENT) return 6;
    cpu.gpr[7]=3; memcpy(vm_base+out,"abc",3);
    if (call(0x8297f1ec,1)) return 7;
    for (int i=0;i<200 && event!=255;++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (getenv("BUZZ_RPCN_TEST_DROP")) {
        for (int i=0;i<200 && event!=UINT32_MAX;++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (event!=UINT32_MAX || call(0xa7bff757,buf) || vm_read32(buf)!=UINT32_MAX) return 14;
        return call(0x0968aa36,0,buf)==SCE_NP_ERROR_OFFLINE ? 0 : 15;
    }
    if (event!=255 || result<64 || result>1024) return 8;
    if (call(0x0968aa36,0,buf) || vm_read32(buf)!=result) return 9;
    if (call(0x0968aa36,out,buf) || vm_read32(out)!=0x21010000) return 10;
    if (call(0x58fa4fcd,8,out) || strcmp(reinterpret_cast<char*>(vm_base+out),"EP9000-BCES00440_00")) return 11;
    vm_write32(buf,3);
    if (call(0x0968aa36,out,buf) || vm_read32(buf)!=3) return 12;
    if (call(0x52a6b523,0)) return 13;
    return 0;
}
int vm_inline_ok = 0;
uint32_t ppu_hle_inject_base = 0;
