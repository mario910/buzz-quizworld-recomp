// Exercise the distributed mod data with the runtime decoders.
#undef NDEBUG
#include "../port/round_voice.cpp"
#include "../port/mod_scene.h"
#include <cassert>
#include <cmath>
#include <set>
#include <utility>
extern "C" void ps3_host_apply_volume(float *out, size_t frames, float *gain) {
    for (size_t i=0; i<2*frames; ++i) out[i] *= *gain;
}
int main() {
    // A standalone scene needs neither a model nor the legacy provider.
    using buzz_scene::submit;
    assert(!submit("example", {"begin"}, 0));
    buzz_mods::catalog["example"].active=true;
    buzz_mods::catalog["other"].active=true;
    assert(submit("example", {"begin"}, 0));
    assert(!submit("other", {"show"}, 0));
    assert(!submit("example", {"circle"}, 5));
    assert(submit("example", {"circle",{0,0,60,0x2266cc,255,0}}, 6));
    assert(!buzz_scene::snapshot());
    assert(submit("example", {"show"}, 0));
    assert(submit("other", {"hide"}, 0));
    auto frame=buzz_scene::snapshot();
    assert(frame && frame->owner=="example" && frame->commands.size()==1);
    assert(submit("example", {"hide"}, 0) && !buzz_scene::snapshot());
    buzz_mods::catalog.clear();
    assert(loadBank(CLASSIC_PATH,13));
    std::ifstream atlasInput(std::filesystem::path(CLASSIC_PATH)/"scene.txt");
    buzz_scene::Mesh map;
    assert(map.read(atlasInput) && map.anchors.size()==178);
    assert(map.anchors.at(map.lookup("Polska")).key=="PL");
    assert(map.anchors.at(map.lookup("Japonia")).key=="JP");
    std::istringstream malformedScene("v 1 0 0\nf 0 1 2 3 ffffff\n");
    assert(!buzz_scene::Mesh{}.read(malformedScene));
    std::ifstream effects(std::filesystem::path(CLASSIC_PATH)/"effects.bin",std::ios::binary);
    auto sounds=buzz_audio::readBank(effects);
    assert(sounds.size()==7);
    unsigned pos=0;
    std::set<std::pair<std::string,unsigned>> seen;
    float block[512], gain=0.5f;
    auto now=std::chrono::steady_clock::now();
    for (const auto& clip : clips) {
        assert(clip.offset==pos && clip.bytes>0 && clip.bytes<=72000);
        pos+=clip.bytes;
        assert(pos<=bank.size());
        assert(seen.emplace(clip.locale,clip.mode).second);
        now+=std::chrono::seconds(30);
        playClip(clip.mode,clip.locale,"",now);
        assert(pending.load()==&clip);
        double energy=0;
        for (unsigned i=0;i<clip.bytes*4;i+=256) {
            std::fill_n(block,512,0.f);
            buzz_round_apply_volume(block,256,&gain);
            for (int j=0;j<512;j+=2) {
                assert(block[j]==block[j+1] && std::abs(block[j])<=gain);
                energy+=block[j]*block[j];
            }
        }
        assert(energy>1);
        std::fill_n(block,512,0.f);
        buzz_round_apply_volume(block,256,&gain);
        for (auto v:block) assert(v==0);
    }
    assert(seen.size()==754);
    for (const char* locale : {"cs","da","de","el","en","en-AU","en-IE","en-US",
                               "es","fi","fr","hr","hu","it","ja","ko","nl","no",
                               "pl","pt","pt-BR","ru","sv","tr","uk","zh"}) {
        for (unsigned mode=1;mode<=29;++mode)
            assert(seen.count({locale,mode})==1);
    }
    // A rapid follow-up, a repeat and unavailable languages must not
    // replace an active line. A new line is eligible once both limits lift.
    now+=std::chrono::seconds(30);
    playClip(14,"pl","",now);
    auto reaction=pending.load();
    assert(reaction->mode==14);
    playClip(15,"pl","",now+std::chrono::seconds(1));
    playClip(14,"pl","",now+std::chrono::seconds(10));
    playClip(15,"","",now+std::chrono::seconds(11));
    playClip(15,"xx","",now+std::chrono::seconds(12));
    assert(pending.load()==reaction);
    buzz_audio::speaking.store(true);
    playClip(15,"pl","",now+std::chrono::seconds(13));
    assert(pending.load()==reaction);
    buzz_audio::speaking.store(false);
    playClip(15,"pl","",now+std::chrono::seconds(14));
    assert(pending.load()->mode==15);
    buzz_round_voice(1,"en-GB","");
    assert(std::string(pending.load()->locale)=="en");
    buzz_round_voice(1,"","Wysoko notowani");
    assert(std::string(pending.load()->locale)=="pl");
    buzz_round_voice(1,"","Рейтинг");
    assert(pending.load()==&stop);
    buzz_round_voice(1,"uk","Рейтинг");
    assert(std::string(pending.load()->locale)=="uk");
    buzz_round_voice(0,"","");
    assert(pending.load()==&stop);
    for (int i=0;i<40;++i) {
        std::fill_n(block,512,.5f);
        buzz_round_apply_volume(block,256,&gain);
    }
    for (auto v:block) assert(v==.25f);
    for (auto event : {"penalty","steal","pot","tile","solved"}) {
        buzz_audio::effect.store(&sounds.at(event));
        double energy=0;
        for (int i=0;i<140;++i) {
            std::fill_n(block,512,0.f);
            buzz_round_apply_volume(block,256,&gain);
            for (float v:block) {
                assert(std::abs(v)<=gain);
                energy+=v*v;
            }
        }
        assert(energy>1);
        for (float v:block) assert(v==0);
    }
    // Both flight effects run through the same volume control as the host.
    for (auto event : {"takeoff","arrival"}) {
        buzz_audio::effect.store(&sounds.at(event));
        double energy=0;
        for (int i=0;i<720;++i) {
            std::fill_n(block,512,0.f);
            buzz_round_apply_volume(block,256,&gain);
            for (float v:block) {
                assert(std::abs(v)<=gain);
                energy+=v*v;
            }
        }
        assert(energy>1);
        for (float v:block) assert(v==0);
    }
    // A truncated or invalid local mod must never publish partial PCM.
    std::string bank="BGT1JP";
    bank.resize(36);
    auto le=[&](unsigned x,int n=4){while(n--){bank+=char(x);x>>=8;}};
    le(44+22050);bank+="RIFF";le(36+22050);bank+="WAVEfmt ";le(16);
    le(1,2);le(1,2);le(22050);le(44100);le(2,2);le(16,2);bank+="data";le(22050);
    for(int i=0;i<11025;++i)le(16384,2);
    std::istringstream input(bank);
    auto clipsByCountry=buzz_audio::readBank(input);
    assert(clipsByCountry.size()==1);
    buzz_audio::music.store(&clipsByCountry.at("JP"));
    for(int i=0;i<3;++i){
        std::fill_n(block,512,0.f);
        buzz_round_apply_volume(block,256,&gain);
    }
    assert(std::abs(block[510]-.13f)<.001f && block[510]==block[511]);
    buzz_audio::play("example","stop","");
    for(int i=0;i<11;++i){
        std::fill_n(block,512,0.f);
        buzz_round_apply_volume(block,256,&gain);
    }
    for(float v:block)assert(v==0);
    buzz_audio::speech.store(&clipsByCountry.at("JP"));
    buzz_audio::mix(block,256);
    assert(buzz_audio::speaking.load());
    for(int i=0;i<94;++i)buzz_audio::mix(block,256);
    assert(!buzz_audio::speaking.load());
    for(auto invalid:{bank.substr(0,bank.size()-1),bank+"x",bank.substr(0,62)+std::string(2,0)+bank.substr(64)}){
        std::istringstream malformed(invalid);
        assert(buzz_audio::readBank(malformed).empty());
    }

}
