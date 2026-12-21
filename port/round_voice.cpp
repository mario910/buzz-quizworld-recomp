#include <ps3emu/host_controls.h>
#include "globe_audio.h"
#include "round_feedback.h"
#include <cmath>
#include <chrono>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <string>

#ifndef BUZZ_NO_ROUND_VOICES
namespace {
struct Clip { std::string locale; unsigned mode, offset, bytes; std::string title; };
std::vector<Clip> clips;
std::vector<unsigned char> bank;
// Loaded once by the script thread. The mixer only sees immutable data
// after the first release-store to pending.
bool loadBank(const std::filesystem::path& path) {
    std::ifstream data(path/"rounds.adpcm",std::ios::binary|std::ios::ate);
    std::ifstream index(path/"clips.tsv");
    if(!index || data.tellg()<=0 || data.tellg()>64*1024*1024)return false;
    std::vector<unsigned char> audio(size_t(data.tellg()));
    data.seekg(0);
    if(!data.read(reinterpret_cast<char*>(audio.data()),audio.size()))return false;
    std::vector<Clip> entries;
    unsigned end=0;
    std::string row;
    while(std::getline(index,row)){
        Clip c;
        std::istringstream fields(row);
        if(!(fields>>c.locale>>c.mode>>c.offset>>c.bytes) || fields.get()!='\t' ||
           c.offset!=end || !c.mode || c.mode>25 || !c.bytes || c.bytes>72000 ||
           entries.size()>=4096 || (end+=c.bytes)>audio.size())return false;
        std::getline(fields,c.title);
        entries.push_back(std::move(c));
    }
    if(end!=audio.size())return false;
    clips.swap(entries);
    bank.swap(audio);
    return true;
}
const Clip stop{};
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
        unsigned data = static_cast<unsigned char>(bank[byte]);
        unsigned code = (cursor++ & 1) ? data & 15 : data >> 4;
        int step = steps[index];
        int diff = (step >> 3) + ((code & 4) ? step : 0) +
                   ((code & 2) ? step >> 1 : 0) + ((code & 1) ? step >> 2 : 0);
        index = std::clamp(index + delta[code & 7], 0, 88);
        return sample = std::clamp(sample + ((code & 8) ? -diff : diff), -32768, 32767);
    }
};
}

static void playClip(unsigned mode, const std::string& locale, const std::string& title,
                     std::chrono::steady_clock::time_point now) {
    // A reaction must never interrupt the round intro or another line.
    // Called on the guest script thread. Keep timing out of the mixer.
    using Clock = std::chrono::steady_clock;
    static Clock::time_point ready, last[26];
    if (mode>=10 && (mode>=26 || locale.empty() || now<ready ||
        now<last[mode]+std::chrono::seconds(24) || buzz_globe::speaking.load())) return;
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
        std::fprintf(stderr,"[round-voice] %s mode=%u bytes=%u\n",choice->locale.c_str(),mode,choice->bytes);
    if (mode>=10) {
        if (choice==&stop) return;
        last[mode]=now;
    }
    ready=now+std::chrono::milliseconds(mode>=10 ? 6000 : choice->bytes/12);
    pending.store(choice);
}
void buzz_round_voice(unsigned mode, const std::string& locale, const std::string& title) {
    static const bool ready=[]{
        const std::string id="buzz.classic-expansion";
        return !clips.empty() || (buzz_mods::query(id,"voice") && loadBank(buzz_mods::folder(id)));
    }();
    if(ready)playClip(mode,locale,title,std::chrono::steady_clock::now());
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
    // Short, independently enveloped notes for the non-retail judgements.
    using buzz_feedback::Cue;
    static Cue feedback=Cue::none;
    static unsigned offset=0;
    if (auto event=buzz_feedback::next.exchange(Cue::none);event!=Cue::none) {
        feedback=event;
        offset=0;
    }
    for (size_t i=0;feedback!=Cue::none && i<frames;++i) {
        const float t=offset++/48000.f;
        auto note=[t](float delay,float hz) {
            float x=t-delay;
            if (x<=0) return 0.f;
            return .09f*std::min(1.f,x*240)*expf(-21*x)*sinf(6.2831853f*hz*x);
        };
        float v=0;
        switch(feedback) {
        case Cue::penalty: v=note(0,294)+note(.08f,196);break;
        case Cue::transfer: v=note(0,784)+note(.08f,392)+note(.18f,988);break;
        case Cue::jackpot: v=note(0,523)+note(.08f,659)+note(.16f,784)+note(.24f,1047);break;
        case Cue::tile: v=note(0,880)+note(.05f,1175);break;
        case Cue::solved: v=note(0,587)+note(.1f,880)+note(.2f,1175);break;
        default: break;
        }
        for (size_t c=2*i;c<2*i+2;++c) stereo[c]=std::clamp(stereo[c]+v,-1.f,1.f);
        if (offset>=33600) feedback=Cue::none;
    }
    ps3_host_apply_volume(stereo, frames, gain);
}
