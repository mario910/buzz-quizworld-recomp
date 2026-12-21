#pragma once
#include "globe.h"
#include "globe_locations.h"
#include "mod_catalog.h"
#include <cstdint>
#include <cstring>

namespace buzz_globe {
struct Recording {
    unsigned rate=0, channels=0;
    std::vector<int16_t> pcm;
};
using TravelBank=std::map<std::string,Recording>;

// Studio writes canonical PCM16 WAV files. Reject incomplete or oversized banks
// as a unit, before publishing any pointers to the audio thread.
inline TravelBank readBank(std::istream& in) {
    auto number=[](const char* p,unsigned n=4){
        uint32_t v=0;
        for(unsigned i=0;i<n;++i)v|=uint32_t(uint8_t(p[i]))<<(8*i);
        return v;
    };
    TravelBank bank;
    char tag[4],entry[36],wav[44];
    if(!in.read(tag,4) || memcmp(tag,"BGT1",4))return {};
    unsigned remaining=64*1024*1024-4;
    while(in.peek()!=EOF){
        if(!in.read(entry,36) || !entry[0] || entry[31] || bank.size()>=1024)return {};
        unsigned size=number(entry+32);
        if(size<=44 || size>4*1024*1024 || size+36>remaining || !in.read(wav,44))return {};
        remaining-=size+36;
        unsigned rate=number(wav+24), channels=number(wav+22,2);
        if(memcmp(wav,"RIFF",4) || number(wav+4)!=size-8 || memcmp(wav+8,"WAVEfmt ",8) ||
           number(wav+16)!=16 || number(wav+20,2)!=1 || channels<1 || channels>2 ||
           rate<8000 || rate>48000 || number(wav+34,2)!=16 || memcmp(wav+36,"data",4) ||
           number(wav+40)!=size-44 || (size-44)%(2*channels) || bank.count(entry))return {};
        auto& clip=bank[entry];
        clip.rate=rate;
        clip.channels=channels;
        clip.pcm.resize((size-44)/2);
        if(!in.read(reinterpret_cast<char*>(clip.pcm.data()),size-44))return {};
    }
    return bank;
}
inline const Recording stopClip{};
inline std::atomic<bool> speaking{false};
inline std::atomic<const Recording*> music{nullptr}, speech{nullptr};

inline bool playAudio(const std::string& locale,const std::string& event,const std::string& place){
    if(event=="stop"){
        music.store(&stopClip);
        speech.store(&stopClip);
        sound.store(3);
        return false;
    }
    static const TravelBank bank=[](){
        const std::string id="buzz.globetrotter.audio";
        if(!buzz_mods::query(id,""))return TravelBank{};
        std::ifstream file(buzz_mods::folder(id)/"travel.bin",std::ios::binary);
        return readBank(file);
    }();
    if(bank.empty())return false;
    if(event=="flight"){
        int index=find(place);
        auto it=index<0 ? bank.end() : bank.find(atlas().places[index].code);
        music.store(it==bank.end()? &stopClip : &it->second);
    }else{
        const auto prefix=locale+"/"+event+"/";
        auto first=bank.lower_bound(prefix);
        auto end=first;
        while(end!=bank.end() && end->first.compare(0,prefix.size(),prefix)==0)++end;
        if(first==end)return false;
        static std::map<std::string,unsigned> takes;
        std::advance(first,takes[prefix]++ % std::distance(first,end));
        speech.store(&first->second);
        return true;
    }
    return false;
}

struct TravelTrack {
    const Recording* clip=nullptr;
    double pos=0;
    int fade=0;
    void update(std::atomic<const Recording*>& pending){
        if(auto next=pending.exchange(nullptr)){
            if(next==&stopClip)fade=2400;
            else {clip=next;pos=0;fade=0;}
        }
    }
    void mix(float* out,float volume){
        if(!clip)return;
        auto& pcm=clip->pcm;
        auto n=clip->channels;
        auto i=size_t(pos)*n;
        auto j=std::min(i+n,pcm.size()-n);
        auto frac=float(pos-size_t(pos));
        volume*=std::min({1.f,float(pos)/(.01f*clip->rate),
            float(pcm.size()/n-pos)/(.12f*clip->rate),fade ? fade/2400.f : 1.f})/32768.f;
        for(unsigned c=0;c<2;++c)
            out[c]+=volume*((1-frac)*pcm[i+c%n]+frac*pcm[j+c%n]);
        pos+=clip->rate/48000.;
        if(pos>=pcm.size()/n || (fade && !--fade))clip=nullptr;
    }
};

inline void mixTravel(float* stereo,size_t frames){
    static TravelTrack anthem,host;
    static float backing=1;
    anthem.update(music);
    host.update(speech);
    for(size_t i=0;i<frames;++i){
        if(!host.clip && !anthem.clip && backing==1)break;
        float target=host.clip ? .28f : anthem.clip ? .45f : 1.f;
        backing=std::clamp(target,backing-.0004f,backing+.0001f);
        auto out=stereo+2*i;
        out[0]*=backing;out[1]*=backing;
        anthem.mix(out,host.clip ? .18f : .52f);
        host.mix(out,.78f);
        for(int c=0;c<2;++c)out[c]=std::clamp(out[c],-1.f,1.f);
    }
    speaking.store(host.clip!=nullptr);
}
}
