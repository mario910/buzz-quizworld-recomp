// Exercise the production adapter without opening any real system devices.
#include <cstdint>
#include <cstring>
#include <deque>
#include <stdexcept>
#include <vector>
#include "buzzer-led-probe.h"

#define CHECK(expr) do { if (!(expr)) throw std::runtime_error(#expr); } while (0)
struct SDL_hid_device_info {
    const char* path;
    unsigned vendor_id, product_id;
    SDL_hid_device_info* next;
};
struct SDL_hid_device {
    bool open = false;
    std::deque<std::vector<uint8_t>> queue;
} a,b;
LedProbe probeA,probeB;
bool fail_output=false;
int SDL_hid_write(SDL_hid_device* d,const unsigned char* bytes,size_t size){
    const bool valid=d->open && (d==&a?probeA:probeB).record(bytes,size);
    return valid && !fail_output ? int(size) : -1;
}
SDL_hid_device_info first{"a",0x054c,2,nullptr},second{"b",0x054c,0x1000,&first},
                    unknown{"0",0x1234,2,&second};
int generation=1, scans=0, init_result=0, exits=0;
int SDL_hid_init(){return init_result;}
void SDL_hid_exit(){++exits;}
unsigned SDL_hid_device_change_count(){return generation;}
SDL_hid_device_info* SDL_hid_enumerate(int vendor,int product){
    CHECK(vendor==0x054c && !product);
    ++scans;
    return &unknown;
}
void SDL_hid_free_enumeration(SDL_hid_device_info*){}
SDL_hid_device* SDL_hid_open_path(const char* path,int exclusive){
    CHECK(!exclusive && (*path=='a'||*path=='b'));
    auto& device=*path=='a'?a:b;
    CHECK(!device.open);
    device.open=true;
    return &device;
}
void SDL_hid_close(SDL_hid_device* device){CHECK(device->open);device->open=false;}
int SDL_hid_read_timeout(SDL_hid_device* device,uint8_t* out,size_t size,int timeout){
    CHECK(device->open && timeout==0);
    if(device->queue.empty())return 0;
    auto packet=device->queue.front();
    device->queue.pop_front();
    if(packet.empty())return -1;
    CHECK(packet.size()<=size);
    std::memcpy(out,packet.data(),packet.size());
    return int(packet.size());
}
struct SDL_Joystick {
    int id, buttons;
    bool attached=true,open=false;
    unsigned bits=0;
} joysticks[]={{11,19},{12,20},{13,20}};
int SDL_NumJoysticks(){return 3;}
int SDL_JoystickGetDeviceVendor(int){return 0x054c;}
int SDL_JoystickGetDeviceProduct(int){return 2;}
int SDL_JoystickGetDeviceInstanceID(int i){return joysticks[i].id;}
SDL_Joystick* SDL_JoystickOpen(int i){
    CHECK(!joysticks[i].open);
    joysticks[i].open=true;
    return &joysticks[i];
}
void SDL_JoystickClose(SDL_Joystick* j){CHECK(j->open);j->open=false;}
int SDL_JoystickNumButtons(SDL_Joystick* j){return j->buttons;}
int SDL_JoystickInstanceID(SDL_Joystick* j){return j->id;}
bool SDL_JoystickGetAttached(SDL_Joystick* j){return j->attached;}
bool SDL_JoystickGetButton(SDL_Joystick* j,int bit){return (j->bits>>bit)&1;}
std::vector<int> events[2];
void publish(unsigned i,uint32_t buttons,bool connected){
    events[i].push_back(connected?int(buttons):-1);
}
#include "../port/buzzer_hid_sdl.h"

int main(){
    buzz_hid::DesktopReceivers receivers(publish);
    CHECK(receivers.init());
    buzz_hid::lights[0].set(5);
    buzz_hid::lights[1].set(10);
    receivers.scan(true);
    receivers.scan(true);
    CHECK(scans==1 && a.open && b.open && !joysticks[1].open);
    CHECK(probeA.expect(1,5) && probeB.expect(1,10));
    buzz_hid::lights[0].set(5);
    for (unsigned mask=0;mask<16;++mask) {
        buzz_hid::lights[0].set(uint8_t(mask|0xf0));
        CHECK(probeA.expect(2+mask,mask));
    }
    CHECK(probeB.expect(1,10));
    auto drain=[&]{
        const auto limit=std::chrono::steady_clock::now()+std::chrono::seconds(2);
        do {
            receivers.poll();
            if(a.queue.empty() && b.queue.empty())return;
            std::this_thread::yield();
        } while(std::chrono::steady_clock::now()<limit);
        CHECK(false);
    };
    a.queue={{127,127,1,0,0},{127,127,0,0,0}};
    b.queue={{0,127,127,0,0,8}};
    drain();
    receivers.poll();
    CHECK(events[0]==std::vector<int>({0,1,0}));
    CHECK(events[1]==std::vector<int>({0,1<<19}));
    a.queue={{1,2},{127,127,1,0,0},{127,127,0,0,0},{127,127,2,0,0}};
    receivers.poll();
    CHECK(events[0]==std::vector<int>({0,1,0,-1,-1,0,2}));
    second.next=nullptr;
    ++generation;
    receivers.scan(false);
    CHECK(!a.open && b.open && events[0].back()==-1 && events[1].back()==1<<19);
    CHECK(probeA.expect(18,0));
    second.next=&first;
    ++generation;
    receivers.scan(false);
    CHECK(a.open && events[0].back()==0);
    CHECK(probeA.expect(19,15));
    b.queue={{}};
    drain();
    CHECK(!b.open && events[1].back()==-1);
    CHECK(probeB.expect(2,0));
    receivers.shutdown();
    CHECK(probeA.expect(20,0));
    CHECK(!a.open && exits==1 && events[0].back()==-1);

    // One receiver visible via both APIs must only occupy one slot.
    unknown.next=&first;
    fail_output=true;
    CHECK(receivers.init());
    receivers.scan(true);
    CHECK(a.open && !joysticks[1].open && !joysticks[2].open);
    CHECK(probeA.expect(21,15));
    a.queue={{127,127,4,0,0}};
    drain();
    CHECK(events[0].back()==4);
    receivers.shutdown();

    // Two identical receivers through the fallback, skipping a short layout.
    init_result=-1;
    CHECK(!receivers.init());
    receivers.scan(true);
    receivers.scan(true);
    CHECK(!joysticks[0].open && joysticks[1].open && joysticks[2].open);
    joysticks[1].bits=1;
    joysticks[2].bits=1<<19;
    receivers.poll();
    CHECK(events[0].back()==1 && events[1].back()==1<<19);
    joysticks[1].attached=false;
    receivers.poll();
    CHECK(events[0].back()==-1 && events[1].back()==1<<19);
    receivers.shutdown();
    CHECK(!joysticks[1].open && !joysticks[2].open && exits==2);
}
