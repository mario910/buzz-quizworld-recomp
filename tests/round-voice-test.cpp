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
    assert(seen.size()==130);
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
}
