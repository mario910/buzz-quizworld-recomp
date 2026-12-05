// Native MPEG-1 decoder (port/native_cri_mpv.h) without game data:
//  - every VLC table is prefix-free and looks each code up to its value;
//  - the integer IDCT meets the IEEE 1180 accuracy limits;
//  - hand-assembled slices decode: an intra macroblock (DC only) and a
//    forward-predicted macroblock with a half-pel vector.
#include "native_cri_mpv.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void tables(const char* name, const cri_mpv::Code* codes, const cri_mpv::Vlc& vlc)
{
    for (const cri_mpv::Code* a = codes; a->bits; ++a)
        for (const cri_mpv::Code* b = codes; b->bits; ++b)
            if (a != b && std::string(b->bits).rfind(a->bits, 0) == 0) {
                std::fprintf(stderr, "FAIL %s: %s is a prefix of %s\n", name, a->bits, b->bits);
                ++failures;
            }
    for (const cri_mpv::Code* c = codes; c->bits; ++c) {
        unsigned bits = 0, n = 0;
        for (const char* p = c->bits; *p; ++p) bits = bits << 1 | (*p == '1'), ++n;
        for (unsigned tail : {0u, 0xFFFFu}) {
            const unsigned index = (bits << (16 - n)) | (tail & ((1u << (16 - n)) - 1));
            CHECK(vlc.length[index] == n && (int)vlc.value[index] == c->value);
        }
    }
}

static double dctBasis(int k, int n) { return (k ? std::sqrt(0.25) : std::sqrt(0.125)) * std::cos((2 * n + 1) * k * 3.14159265358979323846 / 16); }

static void idctAccuracy(int low, int high, bool negate)
{
    std::mt19937 rng(1180u + (unsigned)high);
    std::uniform_int_distribution<int> value(-low, high);
    double err[64] = {}, sq[64] = {};
    int peak = 0;
    const int blocks = 10000;
    for (int b = 0; b < blocks; ++b) {
        double x[64];
        for (int i = 0; i < 64; ++i) x[i] = negate ? -value(rng) : value(rng);
        int32_t coef[64];
        double ref[64];
        for (int u = 0; u < 8; ++u)
            for (int v = 0; v < 8; ++v) {
                double s = 0;
                for (int y = 0; y < 8; ++y)
                    for (int xx = 0; xx < 8; ++xx) s += dctBasis(u, y) * dctBasis(v, xx) * x[y * 8 + xx];
                long r = std::lround(s);
                coef[u * 8 + v] = (int32_t)(r < -2048 ? -2048 : r > 2047 ? 2047 : r);
            }
        for (int y = 0; y < 8; ++y)
            for (int xx = 0; xx < 8; ++xx) {
                double s = 0;
                for (int u = 0; u < 8; ++u)
                    for (int v = 0; v < 8; ++v) s += dctBasis(u, y) * dctBasis(v, xx) * coef[u * 8 + v];
                long r = std::lround(s);
                ref[y * 8 + xx] = (double)(r < -256 ? -256 : r > 255 ? 255 : r);
            }
        cri_mpv::idct_int(coef);
        for (int i = 0; i < 64; ++i) {
            const int out = coef[i] < -256 ? -256 : coef[i] > 255 ? 255 : coef[i];
            const double e = out - ref[i];
            err[i] += e; sq[i] += e * e;
            if (std::abs((int)e) > peak) peak = std::abs((int)e);
        }
    }
    double totalErr = 0, totalSq = 0, worstSq = 0, worstErr = 0;
    for (int i = 0; i < 64; ++i) {
        totalErr += err[i]; totalSq += sq[i];
        worstSq = std::fmax(worstSq, sq[i] / blocks);
        worstErr = std::fmax(worstErr, std::fabs(err[i] / blocks));
    }
    std::printf("IDCT [-%d,%d]%s: peak %d, worst mse %.4f, mse %.4f, worst mean %.4f, mean %.5f\n", low, high, negate ? " negated" : "",
                peak, worstSq, totalSq / (64.0 * blocks), worstErr, std::fabs(totalErr) / (64.0 * blocks));
    CHECK(peak <= 1);
    CHECK(worstSq <= 0.06);
    CHECK(totalSq / (64.0 * blocks) <= 0.02);
    CHECK(worstErr <= 0.015);
    CHECK(std::fabs(totalErr) / (64.0 * blocks) <= 0.0015);
}

struct FlatMem {
    std::vector<uint8_t> bytes = std::vector<uint8_t>(1 << 16, 0);
    uint8_t r8(uint32_t ea) const { return bytes[ea]; }
    void w(uint32_t ea, const uint8_t* s, uint32_t n) { std::memcpy(&bytes[ea], s, n); }
};

static uint32_t put(FlatMem& m, uint32_t ea, const std::string& bits)
{
    std::string b = bits;
    while (b.size() % 8) b += '0';
    for (size_t i = 0; i < b.size(); i += 8) m.bytes[ea + i / 8] = (uint8_t)std::stoi(b.substr(i, 8), nullptr, 2);
    return (uint32_t)(b.size() / 8);
}

static void decodeSlices(const cri_mpv::Tables& tab)
{
    FlatMem mem;
    cri_mpv::Decoder<FlatMem> d;
    d.tab = &tab; d.mem = &mem;
    d.mbWidth = 1; d.mbHeight = 1; d.lumaPitch = 32; d.chromaPitch = 16; d.lumaRows = 32;
    std::memcpy(d.intraQ, cri_mpv::kDefaultIntra, 64);
    std::memset(d.nonIntraQ, 16, 64);
    d.fwd = {0x1000, 0x1000 + 32 * 32, 0x1000 + 32 * 32 + 16 * 16};
    d.out = {0x3000, 0x3000 + 32 * 32, 0x3000 + 32 * 32 + 16 * 16};

    // I picture: one intra macroblock, every block DC size 0 (no change from
    // the 1024 predictor) and end of block: all samples 1024 / 8 = 128.
    d.pic = {};
    d.pic.type = 1;
    const std::string slice = "00000000" "00000000" "00000001" "00000001" "00010" "0";
    std::string mb = "1" "1";  // address increment 1, intra
    for (int i = 0; i < 4; ++i) mb += "100" "10";
    for (int i = 0; i < 2; ++i) mb += "00" "10";
    uint32_t n = put(mem, 0x100, slice + mb);
    CHECK(d.slice(0x100, n));
    bool flat = true;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) flat &= mem.bytes[d.out.y + y * 32 + x] == 128;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) flat &= mem.bytes[d.out.u + y * 16 + x] == 128 && mem.bytes[d.out.v + y * 16 + x] == 128;
    CHECK(flat);

    // P picture: one macroblock, forward motion (+1, +1) half-pel, not coded.
    for (int y = 0; y < 32; ++y)
        for (int x = 0; x < 32; ++x) mem.bytes[d.fwd.y + y * 32 + x] = (uint8_t)(x * 3 + y * 5);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) { mem.bytes[d.fwd.u + y * 16 + x] = (uint8_t)(x + 7 * y); mem.bytes[d.fwd.v + y * 16 + x] = (uint8_t)(200 - x - y); }
    d.pic = {};
    d.pic.type = 2;
    n = put(mem, 0x200, slice + "1" "001" "010" "010");
    CHECK(d.slice(0x200, n));
    bool mc = true;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            auto r = [&](int xx, int yy) { return (int)mem.bytes[d.fwd.y + yy * 32 + xx]; };
            const int want = (r(x, y) + r(x + 1, y) + r(x, y + 1) + r(x + 1, y + 1) + 2) >> 2;
            mc &= mem.bytes[d.out.y + y * 32 + x] == want;
        }
    // Chroma vector (+1 / 2 = 0, truncated): a plain copy.
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
            mc &= mem.bytes[d.out.u + y * 16 + x] == mem.bytes[d.fwd.u + y * 16 + x] &&
                  mem.bytes[d.out.v + y * 16 + x] == mem.bytes[d.fwd.v + y * 16 + x];
    CHECK(mc);
    CHECK(d.stats.errors == 0 && d.stats.macroblocks == 2);
}

int main()
{
    auto* tab = new cri_mpv::Tables;
    tab->build();
    tables("macroblock_address_increment", cri_mpv::kMbaInc, tab->mbaInc);
    tables("macroblock_type I", cri_mpv::kMbTypeI, tab->mbI);
    tables("macroblock_type P", cri_mpv::kMbTypeP, tab->mbP);
    tables("macroblock_type B", cri_mpv::kMbTypeB, tab->mbB);
    tables("coded_block_pattern", cri_mpv::kCbp, tab->cbp);
    tables("motion_code", cri_mpv::kMotion, tab->motion);
    tables("dct_dc_size_luminance", cri_mpv::kDcLuma, tab->dcLuma);
    tables("dct_dc_size_chrominance", cri_mpv::kDcChroma, tab->dcChroma);
    tables("dct_coeff_next", cri_mpv::kDct, tab->dct);
    idctAccuracy(256, 255, false);
    idctAccuracy(256, 255, true);
    idctAccuracy(5, 5, false);
    idctAccuracy(300, 300, false);
    decodeSlices(*tab);
    delete tab;
    std::printf(failures ? "cri-mpv decoder: %d failures\n" : "cri-mpv decoder: ok\n", failures);
    return failures ? 1 : 0;
}
