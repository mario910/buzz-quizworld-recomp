// Opt-in integration test for an isolated desktop with SDL2 >= 2.24.
// Run with no real game controllers attached. See docs/physical-buzzers.md.
#include <SDL.h>
#include "buzzer_input.h"
#include "buzzer_led.h"
#include "buzzer_sdl.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr,"Failed: %s (%s)\n",#expr,SDL_GetError()); std::exit(1); } } while (0)
int main(){
    unsetenv("BUZZ_INPUT_CONFIG");
    unsetenv("BUZZ_PHYSICAL_BUZZERS");
    setenv("BUZZ_IGNORE_SAVED_INPUT","1",1);
    setenv("BUZZ_PULSE_MS","10",1);
    buzz_input_init();
    CHECK(buzz_input_receivers_ready() && buzz_input_players()==8);
    SDL_Joystick* joy[2]{};
    int indices[2]{};
    for(int i=0;i<2;++i){
        SDL_VirtualJoystickDesc desc{};
        desc.version=SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
        desc.nbuttons=20;
        desc.vendor_id=0x054c;
        desc.product_id=i?0x1000:0x0002;
        desc.name=i?"Buzz wireless test":"Buzz wired test";
        indices[i]=SDL_JoystickAttachVirtualEx(&desc);
        CHECK(indices[i]>=0);
        joy[i]=SDL_JoystickOpen(indices[i]);
        CHECK(joy[i]);
    }
    auto frame=[](int focus=1){
        SDL_GameControllerUpdate();
        buzz_input_sdl_frame(focus);
        return buzz_input_poll(0);
    };
    CHECK(!frame());
    CHECK(buzz_input_physical_connected(0) && buzz_input_physical_connected(1));
    buzz_input_lights(0,9);
    buzz_input_lights(1,6);
    CHECK(buzz_hid::lights[0].get()==9 && buzz_hid::lights[1].get()==6);
    for(unsigned bit=0;bit<40;++bit){
        CHECK(!SDL_JoystickSetVirtualButton(joy[bit/20],bit%20,1));
        CHECK(frame()==(uint64_t{1}<<bit));
        CHECK(!SDL_JoystickSetVirtualButton(joy[bit/20],bit%20,0));
        SDL_Delay(20);
        CHECK(!frame());
    }
    CHECK(!SDL_JoystickSetVirtualButton(joy[0],0,1));
    CHECK(frame()==1);
    CHECK(!frame(0) && !frame());
    CHECK(!SDL_JoystickSetVirtualButton(joy[0],0,0));
    CHECK(!frame());
    buzz_input_capture(true);
    CHECK(!SDL_JoystickSetVirtualButton(joy[1],19,1));
    CHECK(!frame() && buzz_input_host_physical_buttons()==16);
    buzz_input_capture(false);
    CHECK(!frame());
    CHECK(!SDL_JoystickSetVirtualButton(joy[1],19,0));
    CHECK(!frame());
    CHECK(!SDL_JoystickSetVirtualButton(joy[1],19,1));
    CHECK(frame()==(uint64_t{1}<<39));
    for(int i=1;i>=0;--i){
        SDL_JoystickClose(joy[i]);
        CHECK(!SDL_JoystickDetachVirtual(indices[i]));
        CHECK(!frame() && !buzz_input_physical_connected(i));
    }
    std::puts("PASS two SDL virtual Buzz receivers, 40 buttons, focus, menu and detach");
}
