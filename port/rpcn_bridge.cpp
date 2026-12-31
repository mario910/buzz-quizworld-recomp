// Optional RPCN session owned by tools/rpcn.py. No host socket changes
// outside this game. Guest callbacks run at cellSysutilCheckCallback.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ppu_recomp.h"
#include "ps3emu/nid.h"
#include "../ps3recomp/runtime/memory/vm.h"
#include <climits>
#include "../ps3recomp/libs/network/sceNp.h"
#include "../ps3recomp/libs/system/cellSysutil.h"
#include "rpcn_ticket.h"
#include "rpcn_social.h"
#include "online_config.h"
extern "C" void np_psnr_setup(const char*, const char*);
#include "rpcn_lobby.h"
#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <chrono>
#include <mutex>
#include <map>
#include <deque>
#include "../ps3recomp/libs/network/sysNet.h"
#include <string_view>
#include <thread>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#endif

extern "C" void ps3_hle_register_ctx(uint32_t, const char*, void (*)(ppu_context*));
extern "C" vm_stack_alloc g_vm_stack_alloc;
extern "C" uint32_t sys_net_bnet_gethostbyname(const char*);

namespace buzz_rpcn {
// NP Basic context-sensitive events. Quiz World reads the roster through
// GetEvent, including the initial presence burst after handler registration.
struct BasicEvent {
    uint8_t kind;
    std::string name, data;
};
struct Basic {
    uint32_t handler{}, arg{};
    std::map<std::string,BasicEvent> roster;
    std::deque<BasicEvent> events;
    std::deque<std::chrono::steady_clock::time_point> sent;

    void notify(uint8_t kind) {
        const u64 args[8] = {kind,0,0,arg};
        cellSysutilQueueGuestCallbackArgs(handler,args);
    }
    void queue(const BasicEvent& event) {
        if (!handler || events.size() >= 512) return;
        events.push_back(event);
        notify(event.kind);
    }
    void receive(std::string_view frame) {
        if (frame.empty()) return;
        auto kind = uint8_t(frame.front());
        frame.remove_prefix(1);
        auto sep = frame.find('\0');
        if (!sep || sep>16 || frame.size()-sep-1 > (kind==2 ? 512 : 128)) return;
        BasicEvent event{kind,std::string(frame.substr(0,sep)),std::string(frame.substr(sep+1))};
        if (kind==10) roster.erase(event.name);
        else if (kind==0 || kind==1 || kind==9) roster[event.name]=event;
        else if (kind!=2 || !roster.count(event.name)) return;
        queue(event);
    }
};

struct Session {
    Basic basic;
    uintptr_t incoming{}, outgoing{};
    uint32_t callback{}, argument{}, host{};
    std::mutex mutex;
    bool connected = true, pending = false;
    int last_status = -1;
    uint64_t ticks{};
    std::chrono::steady_clock::time_point sync;
    std::vector<uint8_t> ticket;

    void notify(uint32_t event, uint32_t result) {
        if (callback) {
            const u64 args[8] = {event, result, argument};
            cellSysutilQueueGuestCallbackArgs(callback, args);
        }
    }
};
// Lives until process exit, including while the reader is blocked on the launcher.
static Session* session;
static uint8_t* guest(uint32_t address) { return vm_base+address; }

static bool transfer(bool send, void* buffer, size_t count) {
    auto handle = send ? session->outgoing : session->incoming;
    auto p = static_cast<uint8_t*>(buffer);
    while (count) {
#ifdef _WIN32
        DWORD n = 0;
        HANDLE pipe = reinterpret_cast<HANDLE>(handle);
        if (!(send ? WriteFile(pipe,p,DWORD(count),&n,nullptr) :
                     ReadFile(pipe,p,DWORD(count),&n,nullptr))) return false;
#else
        auto n = send ? write(int(handle),p,count) : read(int(handle),p,count);
        if (n < 0 && errno == EINTR) continue;
#endif
        if (n <= 0) return false;
        count -= n;
        p += n;
    }
    return true;
}

enum BasicOp { Bind, Unbind, Count, Poll, Presence, Send };
template<BasicOp op> static void basic(ppu_context* c) {
    std::lock_guard lock(session->mutex);
    auto& b = session->basic;
    uint32_t a=c->gpr[3], p=c->gpr[4], q=c->gpr[5], n=c->gpr[6];
    auto invoke = [&]() -> uint32_t {
        constexpr uint32_t invalid=0x8002a665;
        if constexpr (op==Bind || op==Unbind) {
            b.events.clear();
            b.handler = op==Bind ? p : 0;
            b.arg=q;
            if (b.handler) {
                for (auto& pair : b.roster) b.queue(pair.second);
                b.notify(6);
            }
            return 0;
        }
        if constexpr (op==Count) {
            if (!a) return invalid;
            vm_write32(a,uint32_t(b.roster.size()));
            return 0;
        }
        if constexpr (op==Poll) {
            if (b.events.empty()) return 0x8002a66a;
            if (!a || !p || !q || !n) return invalid;
            auto e=std::move(b.events.front());
            b.events.pop_front();
            vm_write32(a,e.kind);
            // SceNpUserInfo = SceNpId (36), online name (52), avatar URL (128).
            memset(guest(p),0,216);
            memcpy(guest(p),e.name.data(),e.name.size());
            memcpy(guest(p+36),e.name.data(),e.name.size());
            uint32_t size=std::min(vm_read32(n),uint32_t(e.data.size()));
            memcpy(guest(q),e.data.data(),size);
            vm_write32(n,size);
            return size==e.data.size() ? 0 : 0x8002a66e;
        }
        std::string request="BQI/";
        if constexpr (op==Presence) {
            if (p>128 || (!a && p)) return invalid;
            request+='P';
            if (p) request.append(reinterpret_cast<char*>(guest(a)),p);
        } else {
            if (!a || !p || !q || q>512) return invalid;
            auto name=reinterpret_cast<char*>(guest(a));
            auto len=strnlen(name,17);
            if (!len || len>16 || !b.roster.count(std::string(name,len))) return invalid;
            const auto now=std::chrono::steady_clock::now();
            while (!b.sent.empty() && now-b.sent.front()>=std::chrono::minutes(1))
                b.sent.pop_front();
            if (b.sent.size()>=20) return 0x8002a66f;
            b.sent.push_back(now);
            request+='M';
            request.append(name,len+1);
            request.append(reinterpret_cast<char*>(guest(p)),q);
        }
        uint32_t size=uint32_t(request.size());
        return session->connected && transfer(true,&size,4) && transfer(true,request.data(),size)
            ? 0 : SCE_NP_ERROR_OFFLINE;
    };
    c->gpr[3]=uint64_t(int64_t(int32_t(invoke())));
}

static void offline(){
    session->connected = false;
    session->ticket.clear();
    if (session->pending) session->notify(SCE_NP_MANAGER_EVENT_GOT_TICKET, SCE_NP_ERROR_OFFLINE);
    session->pending = false;
    session->basic.events.clear();
    session->basic.roster.clear();
    session->notify(uint32_t(SCE_NP_MANAGER_STATUS_OFFLINE), 0);
}

static bool social(std::string_view packet){
    buzz_social::Fields parts;
    for(;;){
        auto pos=packet.find('\0');
        parts.emplace_back(packet.substr(0,pos));
        if(pos==packet.npos)break;
        packet.remove_prefix(pos+1);
    }
    if(parts[0]=="login"){
        if(parts.size()!=3 || parts[1].empty() || parts[1].size()>16)return false;
        auto& clock=parts[2];
        if(std::from_chars(clock.data(),clock.data()+clock.size(),session->ticks).ec!=std::errc{})return false;
        session->sync=std::chrono::steady_clock::now();
        np_psnr_setup(parts[1].c_str(),nullptr);
        session->connected=true;
        session->notify(SCE_NP_MANAGER_STATUS_ONLINE,0);
    }else if(parts[0]=="lost" || parts[0]=="logout"){
        offline();
        np_psnr_setup("PS3Player",nullptr);
    }
    buzz_social::publish(std::move(parts));
    return true;
}

static void receive() {
    uint32_t size;
    while (transfer(false,&size,4) && size && size <= 65536) {
        std::vector<uint8_t> ticket(size);
        if (!transfer(false,ticket.data(),size)) break;
        if (size >= 4 && size <= 128 && !memcmp(ticket.data(),"BQP/",4)) {
            buzz_lobby::receive(std::string(reinterpret_cast<char*>(ticket.data()+4), size-4));
            continue;
        }
        // Lobby submission takes the lobby lock before the session lock.
        // Never take them in the reverse order on the receive thread.
        if (size>=5 && buzz_social::available && !memcmp(ticket.data(),"BQS/",4)) {
            const std::string_view event{reinterpret_cast<char*>(ticket.data()+4),size-4};
            {
                std::lock_guard lock(session->mutex);
                if (!social(event)) break;
            }
            if (event=="lost" || event=="logout") buzz_lobby::disconnected();
            continue;
        }
        std::lock_guard lock(session->mutex);
        if (size>=5 && !memcmp(ticket.data(),"BQI/",4)) {
            if (ticket[4]==2 && buzz_social::available) {
                auto from=reinterpret_cast<char*>(ticket.data()+5);
                auto end=static_cast<char*>(memchr(from,0,size-5));
                if(end && end+2<from+size-5 && end[1]=='0' && end[2]=='\n')
                    buzz_social::publish({"invite"});
            }
            session->basic.receive({reinterpret_cast<char*>(ticket.data()+4),size-4});
            continue;
        }
        std::array<Bytes,10> params;
        if (!session->pending || !parse(ticket,params)) break;
        session->ticket = std::move(ticket);
        session->pending = false;
        session->notify(SCE_NP_MANAGER_EVENT_GOT_TICKET, size);
    }
    {
        std::lock_guard lock(session->mutex);
        offline();
    }
    buzz_lobby::disconnected();
    if(buzz_social::available)buzz_social::publish({"lost"});
    fprintf(stderr,"[rpcn] session closed\n");
}

// DME implements its own DNS client. Reply through the same bound UDP socket
// so normal poll/select and nonblocking reads still work on every platform.
constexpr char server[] = "buzzps3.online.scee.com";
static buzz_revival::Address revival{};
static bool question(Bytes q) {
    constexpr char wire[] = "\x07""buzzps3\x06online\x04scee\x03""com";
    if (q.size() < 12+sizeof(wire)+4 || (q[2]&0xf8) || be(q.subspan(4,2))!=1 ||
        be(q.subspan(12+sizeof(wire),4))!=0x00010001) return false;
    for (size_t i=0;i<sizeof(wire);++i) {
        auto ch = q[12+i];
        if (ch>='A' && ch<='Z') ch += 32;
        if (ch!=wire[i]) return false;
    }
    return true;
}
struct Reply {
    std::array<uint8_t,16> resolver;
    std::array<uint8_t,8> source;
    uint16_t id;
};
static std::mutex dns_mutex;
static std::map<int,Reply> replies;

static void send_datagram(ppu_context* c) {
    const int fd = int(c->gpr[3]);
    const uint32_t buf=c->gpr[4], len=c->gpr[5], to=c->gpr[7], size=c->gpr[8];
    const int flags = int(c->gpr[6]);
    auto forward = [&](uint32_t payload,uint32_t n,uint32_t addr,uint32_t alen) {
        return sys_net_bnet_sendto(fd,reinterpret_cast<void*>(uintptr_t(payload)),n,flags,
            reinterpret_cast<sys_net_sockaddr*>(uintptr_t(addr)),alen);
    };
    if (to && size>=16 && to<=UINT32_MAX-16 && guest(to)[1]==2 &&
        guest(to)[2]==0 && guest(to)[3]==53 && buf && len<=512 && buf<=UINT32_MAX-len) {
        Bytes q{guest(buf),len};
        if (question(q)) {
            std::lock_guard lock(dns_mutex);
            auto addr=session->host+144, data=addr+16;
            int rc=sys_net_bnet_getsockname(fd,reinterpret_cast<sys_net_sockaddr*>(uintptr_t(addr)),nullptr);
            if (!rc && (guest(addr)[2] || guest(addr)[3])) {
                if (!vm_read32(addr+4)) vm_write32(addr+4,0x7f000001);
                Reply r{};
                memcpy(r.resolver.data(),guest(to),16);
                memcpy(r.source.data(),guest(addr),8);
                r.id=uint16_t(be(q.first(2)));
                constexpr size_t end=12+sizeof(server)+1+4;
                memcpy(guest(data),q.data(),end);
                guest(data)[2]=0x80|(q[2]&1);
                guest(data)[3]=0x80;
                vm_write32(data+4,0x00010001);
                vm_write32(data+8,0);
                constexpr uint8_t answer[]={0xc0,12,0,1,0,1,0,0,0,60,0,4};
                memcpy(guest(data+end),answer,sizeof(answer));
                memcpy(guest(data+end+sizeof(answer)),revival.data(),4);
                rc=forward(data,end+16,addr,16);
                if (rc==end+16) {
                    replies[fd]=r;
                    fprintf(stderr,"[rpcn] DME DNS reply queued\n");
                    c->gpr[3]=len;
                    return;
                }
            }
            fprintf(stderr,"[rpcn] DME DNS delivery failed (%d)\n",rc);
            c->gpr[3]=rc<0 ? rc : -1;
            return;
        }
        fprintf(stderr,"[rpcn] other DNS query (%u bytes), using SDK\n",len);
    }
    c->gpr[3]=forward(buf,len,to,size);
}

static void receive_datagram(ppu_context* c) {
    const int fd=int(c->gpr[3]);
    const uint32_t buf=c->gpr[4], from=c->gpr[7];
    int n=sys_net_bnet_recvfrom(fd,reinterpret_cast<void*>(uintptr_t(buf)),uint32_t(c->gpr[5]),
        int(c->gpr[6]),reinterpret_cast<sys_net_sockaddr*>(uintptr_t(from)),
        reinterpret_cast<uint32_t*>(uintptr_t(uint32_t(c->gpr[8]))));
    c->gpr[3]=n;
    if (n<12 || !from || !buf || guest(buf)[2]>>7!=1) return;
    std::lock_guard lock(dns_mutex);
    auto it=replies.find(fd);
    if (it!=replies.end() && it->second.id==be({guest(buf),2}) &&
        !memcmp(guest(from),it->second.source.data(),8)) {
        memcpy(guest(from),it->second.resolver.data(),16);
        fprintf(stderr,"[rpcn] DME DNS reply read\n");
        if (!(c->gpr[6]&2)) replies.erase(it); // MSG_PEEK
    }
}

static void dns(ppu_context* c) {
    const auto address = uint32_t(c->gpr[3]);
    const auto* name = address ? reinterpret_cast<const char*>(vm_base+address) : nullptr;

    if (name && !strncmp(name,server,sizeof(server))) {
        c->gpr[3] = session->host;
        return;
    }
    c->gpr[3] = sys_net_bnet_gethostbyname(reinterpret_cast<const char*>(uintptr_t(address)));
}

static uint32_t request(ppu_context* c) {
    auto service = uint32_t(c->gpr[5]), cookie = uint32_t(c->gpr[6]), length = uint32_t(c->gpr[7]);
    if (!c->gpr[3] || !service || service > UINT32_MAX-25 || length > 1024 ||
        (length && (!cookie || cookie > UINT32_MAX-length))) return SCE_NP_AUTH_EINVALID_ARGUMENT;
    if (session->pending) return SCE_NP_ERROR_INVALID_STATE;
    auto end = static_cast<uint8_t*>(memchr(guest(service),0,25));
    if (!end || end == guest(service)) return SCE_NP_AUTH_EINVALID_ARGUMENT;
    const auto bytes = uint32_t(end-guest(service)+1);
    uint32_t size = bytes + length;
    session->ticket.clear();
    if (!transfer(true,&size,4) || !transfer(true,guest(service),bytes) ||
        (length && !transfer(true,guest(cookie),length))) return SCE_NP_ERROR_OFFLINE;
    session->pending = true;
    return 0;
}

static uint32_t read_ticket(ppu_context* c) {
    const auto dest = uint32_t(c->gpr[3]), size = uint32_t(c->gpr[4]);
    if (!size) return SCE_NP_ERROR_INVALID_ARGUMENT;
    uint32_t count = uint32_t(session->ticket.size());
    if (dest) {
        count = std::min(count, vm_read32(size));
        if (dest > UINT32_MAX-count) return SCE_NP_ERROR_INVALID_ARGUMENT;
        if (count) memcpy(guest(dest),session->ticket.data(),count);
    }
    vm_write32(size,count);
    return 0;
}

static uint32_t param(ppu_context* c) {
    const auto id = uint32_t(c->gpr[3]), dest = uint32_t(c->gpr[4]);
    if (!dest || id>11 || dest>UINT32_MAX-32) return SCE_NP_ERROR_INVALID_ARGUMENT;
    std::array<Bytes,10> fields;
    if (!parse(session->ticket,fields)) return SCE_NP_ERROR_INVALID_STATE;
    if (id < fields.size()) memcpy(guest(dest),fields[id].data(),fields[id].size());
    else vm_write64(dest,0); // No status duration or DOB in RPCN tickets.
    return 0;
}

enum Operation { Status, Register, Unregister, Clock, Request, Read, Param };
template<Operation op> static void manager(ppu_context* c) {
    std::lock_guard lock(session->mutex);
    const auto a = uint32_t(c->gpr[3]);
    auto invoke = [&]() -> uint32_t {
        if constexpr (op == Unregister) {
            session->callback = 0;
            return 0;
        }
        // Keep the SDK's NP initialization check, using a private scratch word.
        auto rc = sceNpManagerGetStatus(reinterpret_cast<s32*>(uintptr_t(session->host+128)));
        if (rc) return rc;
        if constexpr (op == Status) {
            if (!a) return SCE_NP_ERROR_INVALID_ARGUMENT;
            vm_write32(a,session->connected ? SCE_NP_MANAGER_STATUS_ONLINE : SCE_NP_MANAGER_STATUS_OFFLINE);
            return 0;
        }
        if constexpr (op == Register) {
            session->callback = a;
            session->argument = uint32_t(c->gpr[4]);
            if(session->connected)session->notify(SCE_NP_MANAGER_STATUS_ONLINE,0);
            return 0;
        }
        if (!session->connected) return SCE_NP_ERROR_OFFLINE;
        if constexpr (op == Clock) {
            if (!a) return SCE_NP_ERROR_INVALID_ARGUMENT;
            using namespace std::chrono;
            const auto elapsed = duration_cast<microseconds>(steady_clock::now()-session->sync);
            vm_write64(a,session->ticks+elapsed.count());
            return 0;
        }
        if constexpr (op == Request) return request(c);
        if constexpr (op == Read) return read_ticket(c);
        return param(c);
    };
    const auto rc = invoke();
    constexpr const char* names[] = {"status","register","unregister","time","request ticket","read ticket","parameter"};
    bool log = rc || op!=Clock;
    if constexpr (op == Status) {
        const int status = rc ? -2 : int(session->connected);
        log = session->last_status != status;
        session->last_status = status;
    }
    if (log) fprintf(stderr,"[rpcn] %s rc=%08x online=%d\n",names[op],rc,int(session->connected));
    c->gpr[3] = uint64_t(int64_t(int32_t(rc)));
}
}

void buzz_rpcn_register_dns() {
    if (buzz_revival::attached()) {
        ps3_hle_register_ctx(ps3_compute_nid("sendto"), "sendto", buzz_rpcn::send_datagram);
        ps3_hle_register_ctx(ps3_compute_nid("recvfrom"), "recvfrom", buzz_rpcn::receive_datagram);
        ps3_hle_register_ctx(ps3_compute_nid("gethostbyname"), "gethostbyname", buzz_rpcn::dns);
    }
}

bool buzz_rpcn_init() {
    using namespace buzz_rpcn;
    const auto text = getenv("BUZZ_RPCN_PIPE");
    if (!text) return true;
    const auto endpoint = buzz_revival::endpoint();
    if (!endpoint) return true;
    revival = *endpoint;
    if (!getenv("PS3_NET_ONLINE") || !getenv("PS3_NP_ONLINE_ID") || getenv("PSNR_SERVER")) return false;
    session = new Session;
    auto end = text + strlen(text);
    auto first = std::from_chars(text,end,session->incoming);
    if (first.ec!=std::errc{} || first.ptr==end || *first.ptr!=',') return false;
    auto second = std::from_chars(first.ptr+1,end,session->outgoing);
    if (second.ec!=std::errc{} || second.ptr!=end) return false;
    for (auto handle : {session->incoming,session->outgoing}) {
#ifdef _WIN32
        HANDLE pipe = reinterpret_cast<HANDLE>(handle);
        if (GetFileType(pipe)!=FILE_TYPE_PIPE || !SetHandleInformation(pipe,HANDLE_FLAG_INHERIT,0)) return false;
#else
        if (handle <= 2 || handle > INT_MAX || fcntl(int(handle),F_SETFD,FD_CLOEXEC)<0) return false;
#endif
    }
#ifndef _WIN32
    signal(SIGPIPE,SIG_IGN);
#endif
    char hello[4];
    if (!transfer(false,hello,4)) return false;
    const bool panel=!memcmp(hello,"BQSO",4);
    if (!panel && memcmp(hello,"RPCN",4)) return false;
    if (!transfer(false,&session->ticks,8) || (!panel && !session->ticks)) return false;
    session->connected=session->ticks!=0;
    if(panel){
        buzz_social::submit=[](std::string& data){
            std::lock_guard lock(session->mutex);
            uint32_t size=uint32_t(data.size());
            return size<=1049 && transfer(true,&size,4) && transfer(true,data.data(),size);
        };
        if(session->connected)buzz_social::publish({"login",getenv("PS3_NP_ONLINE_ID")});
        buzz_social::available=true;
    }
    session->sync = std::chrono::steady_clock::now();
    auto h = session->host = vm_stack_allocate(&g_vm_stack_alloc,256);
    if (!h || vm_commit(h,256)) return false;
    // Guest IPv4 hostent, in the same format as sysNet.c.
    memset(guest(h),0,256);
    vm_write32(h,h+64); vm_write32(h+4,h+32); vm_write32(h+8,2);
    vm_write32(h+12,4); vm_write32(h+16,h+40); vm_write32(h+40,h+48);
    memcpy(guest(h+48),revival.data(),4);
    strcpy(reinterpret_cast<char*>(guest(h+64)),server);
    auto hook = [](const char* name, void (*fn)(ppu_context*)) {
        ps3_hle_register_ctx(ps3_compute_nid(name), name, fn);
    };
    hook("sceNpBasicRegisterContextSensitiveHandler",basic<Bind>);
    hook("sceNpBasicUnregisterHandler",basic<Unbind>);
    hook("sceNpBasicGetFriendListEntryCount",basic<Count>);
    hook("sceNpBasicGetEvent",basic<Poll>);
    hook("sceNpBasicSetPresence",basic<Presence>);
    hook("sceNpBasicSendMessage",basic<Send>);
    hook("sceNpManagerGetStatus",manager<Status>);
    hook("sceNpManagerRegisterCallback",manager<Register>);
    hook("sceNpManagerUnregisterCallback",manager<Unregister>);
    hook("sceNpManagerGetNetworkTime",manager<Clock>);
    hook("sceNpManagerRequestTicket2",manager<Request>);
    hook("sceNpManagerGetTicket",manager<Read>);
    hook("sceNpManagerGetTicketParam",manager<Param>);
    buzz_lobby::submit = [](std::string request) {
        std::lock_guard lock(session->mutex);
        request = "BQP/" + request;
        uint32_t size = uint32_t(request.size());
        return session->connected && transfer(true,&size,4) && transfer(true,request.data(),size);
    };
    std::thread(receive).detach();
    fprintf(stderr,"[rpcn] RPCN session attached, Buzz Revival host override active (BuzzSocial-v1)\n");
    return true;
}
