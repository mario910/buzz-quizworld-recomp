// Compile with the generated round_audio.inc directory on the include path.
#undef NDEBUG
#include "../port/round_voice.cpp"
#include <cassert>
#include <cmath>
#include <set>
#include <utility>
extern "C" void ps3_host_apply_volume(float *out, size_t frames, float *gain) {
    for (size_t i=0; i<2*frames; ++i) out[i] *= *gain;
}
int main() {
    unsigned pos=0;
    std::set<std::pair<std::string,unsigned>> seen;
    float block[512], gain=0.5f;
    for (const auto& clip : clips) {
        assert(clip.offset==pos && clip.bytes>0 && clip.bytes<=72000);
        pos+=clip.bytes;
        assert(pos<=sizeof(bank)/4097*4096);
        assert(seen.emplace(clip.locale,clip.mode).second);
        buzz_round_voice(clip.mode,clip.locale,"");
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
    assert(seen.size()==234);
    for (const char* locale : {"cs","da","de","el","en","en-AU","en-IE","en-US",
                               "es","fi","fr","hr","hu","it","ja","ko","nl","no",
                               "pl","pt","pt-BR","ru","sv","tr","uk","zh"}) {
        for (unsigned mode=1;mode<=9;++mode)
            assert(seen.count({locale,mode})==1);
    }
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
    // Both flight effects run through the same volume control as the host.
    for (float seconds : {0.f, 3.9f}) {
        buzz_globe::publish({"Polska","Japonia",{},seconds});
        assert(buzz_globe::snapshot().destination=="Japonia");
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
    auto clipsByCountry=buzz_globe::readBank(input);
    assert(clipsByCountry.size()==1);
    buzz_globe::music.store(&clipsByCountry.at("JP"));
    for(int i=0;i<3;++i){
        std::fill_n(block,512,0.f);
        buzz_round_apply_volume(block,256,&gain);
    }
    assert(std::abs(block[510]-.13f)<.001f && block[510]==block[511]);
    buzz_globe::playAudio("pl","stop","");
    for(int i=0;i<11;++i){
        std::fill_n(block,512,0.f);
        buzz_round_apply_volume(block,256,&gain);
    }
    for(float v:block)assert(v==0);
    buzz_globe::speech.store(&clipsByCountry.at("JP"));
    buzz_globe::mixTravel(block,256);
    assert(buzz_globe::speaking.load());
    for(int i=0;i<94;++i)buzz_globe::mixTravel(block,256);
    assert(!buzz_globe::speaking.load());
    for(auto invalid:{bank.substr(0,bank.size()-1),bank+"x",bank.substr(0,62)+std::string(2,0)+bank.substr(64)}){
        std::istringstream malformed(invalid);
        assert(buzz_globe::readBank(malformed).empty());
    }
    buzz_globe::publish({});
    assert(!buzz_globe::snapshot().active());
}
