#pragma once
// The window thread owns discovery and input. Each HID output worker
// shares the handle under its own I/O mutex and stops before close.
#include "buzzer_hid.h"
#include "buzzer_led.h"
#include <algorithm>
#include <array>
#include <string>
#include <vector>

namespace buzz_hid {
class DesktopReceivers {
    struct Slot {
        SDL_hid_device* hid = nullptr;
        SDL_Joystick* joystick = nullptr;
        std::string path;
        unsigned product = 0;
        UsbReports reports;
    };
    std::array<Slot,2> slots{};
    std::mutex io[2];
    bool hid_ready = false;
    bool scanned = false;
    uint32_t generation = 0;
    using Publish = void (*)(unsigned,uint32_t,bool);
    Publish publish;

    void remove(unsigned i) {
        auto& s = slots[i];
        if (s.hid) {
            lights[i].detach();
            SDL_hid_close(s.hid);
        }
        if (s.joystick) SDL_JoystickClose(s.joystick);
        s = {};
        publish(i,0,false);
    }
    void scan_hid() {
        const auto current = SDL_hid_device_change_count();
        if (scanned && current && current == generation) return;
        generation = current;
        scanned = true;
        std::vector<std::pair<std::string,unsigned>> devices;
        auto* list = SDL_hid_enumerate(0x054c,0);
        for (auto* p = list; p; p = p->next) {
            if (supported(p->vendor_id,p->product_id) && p->path && *p->path)
                devices.emplace_back(p->path,p->product_id);
        }
        SDL_hid_free_enumeration(list);
        std::sort(devices.begin(),devices.end());
        for (unsigned i=0;i<slots.size();++i) {
            auto& s = slots[i];
            if (s.hid && !std::binary_search(devices.begin(),devices.end(),
                                             std::make_pair(s.path,s.product))) remove(i);
        }
        for (const auto& device : devices) {
            const auto& path = device.first;
            const auto product = device.second;
            // SDL2 does not provide a portable common path between the two
            // APIs. Never mix them for one product, even at hotplug.
            if (std::any_of(slots.begin(),slots.end(),[&](const Slot& s){
                return s.path == path || (s.joystick && s.product == product);
            })) continue;
            const auto i = free_slot();
            if (i == slots.size()) break;
            auto* hid = SDL_hid_open_path(path.c_str(),0);
            if (!hid) continue;
            auto& s = slots[i];
            s.hid = hid;
            s.path = path;
            s.product = product;
            lights[i].attach(i,[this,i,hid](const LedReport& report){
                std::lock_guard lock(io[i]);
                return SDL_hid_write(hid,report.data(),report.size())==int(report.size());
            });
            publish(i,0,true);
        }
    }
    unsigned free_slot() const {
        for (unsigned i=0;i<slots.size();++i) if (!slots[i].product) return i;
        return unsigned(slots.size());
    }
public:
    explicit DesktopReceivers(Publish output):publish(output){}
    bool init() {
        hid_ready = SDL_hid_init() == 0;
        return hid_ready;
    }
    void scan(bool joysticks_ready) {
        if (hid_ready) scan_hid();
        if (!joysticks_ready) return;
        const int count = SDL_NumJoysticks();
        for (int index=0;index<count;++index) {
            const unsigned product = SDL_JoystickGetDeviceProduct(index);
            if (!supported(SDL_JoystickGetDeviceVendor(index),product)) continue;
            const auto id = SDL_JoystickGetDeviceInstanceID(index);
            if (id < 0 || std::any_of(slots.begin(),slots.end(),[&](const Slot& s){
                return (s.hid && s.product == product) ||
                       (s.joystick && SDL_JoystickInstanceID(s.joystick) == id);
            })) continue;
            const auto i = free_slot();
            if (i == slots.size()) break;
            auto* joy = SDL_JoystickOpen(index);
            if (!joy) continue;
            if (SDL_JoystickNumButtons(joy)<20 || SDL_JoystickInstanceID(joy)!=id) {
                SDL_JoystickClose(joy);
                continue;
            }
            slots[i].joystick = joy;
            slots[i].product = product;
            publish(i,0,true);
        }
    }
    void poll() {
        for (unsigned i=0;i<slots.size();++i) {
            auto& s = slots[i];
            if (s.joystick) {
                if (!SDL_JoystickGetAttached(s.joystick)) { remove(i); scanned=false; continue; }
                uint32_t buttons = 0;
                for (int bit=0;bit<20;++bit)
                    if (SDL_JoystickGetButton(s.joystick,bit)) buttons |= 1u<<bit;
                publish(i,buttons,true);
            }
            if (!s.hid) continue;
            // Deliver both edges of short taps. Bound work per pump and
            // use timeout zero so idle receivers never block rendering.
            for (int n=0;n<32;++n) {
                uint8_t bytes[64];
                std::unique_lock lock(io[i],std::try_to_lock);
                if (!lock) break; // an output transfer is in progress
                const int size = SDL_hid_read_timeout(s.hid,bytes,sizeof bytes,0);
                lock.unlock();
                if (!size) break;
                if (size<0) { remove(i); scanned=false; break; }
                uint32_t buttons = 0;
                const bool valid = s.reports.read(bytes,size_t(size),buttons);
                publish(i,buttons,valid);
            }
        }
    }
    void shutdown() {
        for (unsigned i=0;i<slots.size();++i) if (slots[i].product) remove(i);
        if (hid_ready) SDL_hid_exit();
        hid_ready = scanned = false;
    }
};
}
