#include <ps3emu/host_controls.h>
#include "globe_audio.h"
#include <cmath>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#ifndef BUZZ_NO_ROUND_VOICES
namespace {
struct Clip { const char *locale; unsigned mode, offset, bytes; const char *title; };
constexpr Clip clips[] = {
#include "voices/index.inc"
};
constexpr char bank[][4097] = {
#include "round_audio.inc"
};
constexpr bool validBank() {
    unsigned end = 0;
    for (const auto& clip : clips) {
        if (clip.offset != end || !clip.bytes || clip.bytes > 72000) return false;
        end += clip.bytes;
    }
    return end <= sizeof(bank)/4097*4096;
}
static_assert(validBank(), "Invalid round announcement index");
constexpr Clip stop{};
std::atomic<const Clip*> pending{nullptr};

// Mono 24 kHz IMA ADPCM, high nibble first. Only the mixer owns this state.
struct Player {
    unsigned cursor = 0, end = 0;
    int sample = 0, index = 0;
    int next() {
        static constexpr int delta[] = {-1,-1,-1,-1,2,4,6,8};
        static constexpr int steps[] = {
            7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,
            88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,
            544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,
            2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,
            10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
        unsigned byte = cursor / 2;
        unsigned data = static_cast<unsigned char>(bank[byte / 4096][byte % 4096]);
        unsigned code = (cursor++ & 1) ? data & 15 : data >> 4;
        int step = steps[index];
        int diff = (step >> 3) + ((code & 4) ? step : 0) +
                   ((code & 2) ? step >> 1 : 0) + ((code & 1) ? step >> 2 : 0);
        index = std::clamp(index + delta[code & 7], 0, 88);
        return sample = std::clamp(sample + ((code & 8) ? -diff : diff), -32768, 32767);
    }
};
}

void buzz_round_voice(unsigned mode, const std::string& locale, const std::string& title) {
    const Clip *choice = &stop;
    const auto base = locale.substr(0,locale.find('-'));
    for (const auto& clip : clips) {
        if (clip.mode != mode) continue;
        if (locale == clip.locale) { choice = &clip; break; }
        // Older packs only provide the translated title.
        if (locale.empty() && title == clip.title) {
            if (choice != &stop) {
                // A regional variant can use its base voice. Identical titles
                // in unrelated languages (e.g. Russian/Ukrainian) are ambiguous.
                if (std::string(clip.locale).find(std::string(choice->locale) + "-") == 0) continue;
                choice = &stop;
                break;
            }
            choice = &clip;
        } else if (!locale.empty() && base == clip.locale) {
            choice = &clip;
        }
    }
    if (choice != &stop && std::getenv("BUZZ_ROUND_TRACE"))
        std::fprintf(stderr,"[round-voice] %s mode=%u bytes=%u\n",choice->locale,mode,choice->bytes);
    pending.store(choice);
}

#endif
extern "C" void buzz_round_apply_volume(float *stereo, size_t frames, float *gain) {
#ifndef BUZZ_NO_ROUND_VOICES
    static Player player;
    // Lower the backing track by ~8 dB over 50 ms, then restore it over
    // 200 ms, even if the player leaves the bumper early.
    static float backing = 1.f;
    if (auto clip = pending.exchange(nullptr))
        player = {clip->offset * 2, (clip->offset + clip->bytes) * 2};
    for (size_t i = 0; i + 1 < frames; i += 2) {
        const bool active = player.cursor < player.end;
        if (!active && backing == 1.f) break;
        backing = active ? std::max(.4f, backing - .6f/1200)
                         : std::min(1.f, backing + .6f/4800);
        int prev = active ? player.sample : 0;
        int sample = active ? player.next() : 0;
        for (size_t j = 0; j < 4; ++j) {
            float& out = stereo[2*i+j];
            float voice = float(j < 2 ? (prev+sample)/2 : sample) / 32768.f;
            out = std::clamp(out * backing + voice, -1.f, 1.f);
        }
    }
#endif
    buzz_globe::mixTravel(stereo, frames);
    // Original fly-by and two-note arrival cue, synthesized at 48 kHz.
    static int cue=0, cursor=0;
    static unsigned noise=1;
    static float wind=0;
    if (int event=buzz_globe::sound.exchange(0)) {
        cue=event==3 ? 0 : event;
        cursor=0;
    }
    for(size_t i=0;cue && i<frames;++i,++cursor){
        float t=cursor/48000.f;
        float sample;
        if(cue==1){
            noise=noise*1664525u+1013904223u;
            wind+=.12f*((noise>>16)/32768.f-1.f-wind);
            float envelope=sinf(3.14159265f*t/3.8f);
            sample=envelope*envelope*(.31f*wind+.048f*sinf(6.2831853f*t*(172-14*t)));
            if(cursor>=182399)cue=0;
        }else{
            auto bell=[](float x,float hz){
                if(x<=0)return 0.f;
                return .13f*std::min(1.f,x*180)*expf(-5*x)*sinf(6.2831853f*hz*x);
            };
            sample=bell(t,784)+bell(t-.15f,1174.66f);
            if(cursor>=57599)cue=0;
        }
        for(int channel=0;channel<2;channel++)
            stereo[2*i+channel]=std::clamp(stereo[2*i+channel]+sample,-1.f,1.f);
    }
    ps3_host_apply_volume(stereo, frames, gain);
}
