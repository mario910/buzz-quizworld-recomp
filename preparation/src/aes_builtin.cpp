// Built-in AES-128/256 ECB and CBC for platforms without a system crypto
// library BuzzPrepare can link (Android). ARMv8 uses the AES instructions;
// other targets use the reference byte-oriented cipher (validation only).
#include "aes_builtin.h"
#include <cstring>
#if defined(__aarch64__)
#include <arm_neon.h>
#define BUZZ_AES_ARMV8 1
#endif

namespace prepare {
namespace {
constexpr std::uint8_t sbox[256] = {
    0x63, 0x7c, 0x77, 0x7b, 0xf2, 0x6b, 0x6f, 0xc5, 0x30, 0x01, 0x67, 0x2b, 0xfe, 0xd7, 0xab, 0x76,
    0xca, 0x82, 0xc9, 0x7d, 0xfa, 0x59, 0x47, 0xf0, 0xad, 0xd4, 0xa2, 0xaf, 0x9c, 0xa4, 0x72, 0xc0,
    0xb7, 0xfd, 0x93, 0x26, 0x36, 0x3f, 0xf7, 0xcc, 0x34, 0xa5, 0xe5, 0xf1, 0x71, 0xd8, 0x31, 0x15,
    0x04, 0xc7, 0x23, 0xc3, 0x18, 0x96, 0x05, 0x9a, 0x07, 0x12, 0x80, 0xe2, 0xeb, 0x27, 0xb2, 0x75,
    0x09, 0x83, 0x2c, 0x1a, 0x1b, 0x6e, 0x5a, 0xa0, 0x52, 0x3b, 0xd6, 0xb3, 0x29, 0xe3, 0x2f, 0x84,
    0x53, 0xd1, 0x00, 0xed, 0x20, 0xfc, 0xb1, 0x5b, 0x6a, 0xcb, 0xbe, 0x39, 0x4a, 0x4c, 0x58, 0xcf,
    0xd0, 0xef, 0xaa, 0xfb, 0x43, 0x4d, 0x33, 0x85, 0x45, 0xf9, 0x02, 0x7f, 0x50, 0x3c, 0x9f, 0xa8,
    0x51, 0xa3, 0x40, 0x8f, 0x92, 0x9d, 0x38, 0xf5, 0xbc, 0xb6, 0xda, 0x21, 0x10, 0xff, 0xf3, 0xd2,
    0xcd, 0x0c, 0x13, 0xec, 0x5f, 0x97, 0x44, 0x17, 0xc4, 0xa7, 0x7e, 0x3d, 0x64, 0x5d, 0x19, 0x73,
    0x60, 0x81, 0x4f, 0xdc, 0x22, 0x2a, 0x90, 0x88, 0x46, 0xee, 0xb8, 0x14, 0xde, 0x5e, 0x0b, 0xdb,
    0xe0, 0x32, 0x3a, 0x0a, 0x49, 0x06, 0x24, 0x5c, 0xc2, 0xd3, 0xac, 0x62, 0x91, 0x95, 0xe4, 0x79,
    0xe7, 0xc8, 0x37, 0x6d, 0x8d, 0xd5, 0x4e, 0xa9, 0x6c, 0x56, 0xf4, 0xea, 0x65, 0x7a, 0xae, 0x08,
    0xba, 0x78, 0x25, 0x2e, 0x1c, 0xa6, 0xb4, 0xc6, 0xe8, 0xdd, 0x74, 0x1f, 0x4b, 0xbd, 0x8b, 0x8a,
    0x70, 0x3e, 0xb5, 0x66, 0x48, 0x03, 0xf6, 0x0e, 0x61, 0x35, 0x57, 0xb9, 0x86, 0xc1, 0x1d, 0x9e,
    0xe1, 0xf8, 0x98, 0x11, 0x69, 0xd9, 0x8e, 0x94, 0x9b, 0x1e, 0x87, 0xe9, 0xce, 0x55, 0x28, 0xdf,
    0x8c, 0xa1, 0x89, 0x0d, 0xbf, 0xe6, 0x42, 0x68, 0x41, 0x99, 0x2d, 0x0f, 0xb0, 0x54, 0xbb, 0x16};

std::uint8_t xtime(std::uint8_t x) { return std::uint8_t((x << 1) ^ ((x & 0x80) ? 0x1b : 0)); }

std::uint8_t multiply(std::uint8_t a, std::uint8_t b) {
    std::uint8_t result = 0;
    while (b) {
        if (b & 1)
            result ^= a;
        a = xtime(a);
        b >>= 1;
    }
    return result;
}
} // namespace

AesKey::AesKey(const std::uint8_t *key, int bytes) {
    const int nk = bytes / 4;
    rounds = nk + 6;
    const int words = 4 * (rounds + 1);
    std::uint8_t rcon = 1;
    std::memcpy(encrypt, key, std::size_t(bytes));
    for (int i = nk; i < words; ++i) {
        std::uint8_t t[4];
        std::memcpy(t, encrypt + 4 * (i - 1), 4);
        if (i % nk == 0) {
            const std::uint8_t first = t[0];
            t[0] = std::uint8_t(sbox[t[1]] ^ rcon);
            t[1] = sbox[t[2]];
            t[2] = sbox[t[3]];
            t[3] = sbox[first];
            rcon = xtime(rcon);
        } else if (nk > 6 && i % nk == 4) {
            for (auto &b : t)
                b = sbox[b];
        }
        for (int j = 0; j < 4; ++j)
            encrypt[4 * i + j] = std::uint8_t(encrypt[4 * (i - nk) + j] ^ t[j]);
    }
    // Equivalent inverse cipher: reversed round keys, InvMixColumns on the inner ones.
    std::memcpy(decrypt, encrypt + 16 * rounds, 16);
    std::memcpy(decrypt + 16 * rounds, encrypt, 16);
    for (int r = 1; r < rounds; ++r) {
        const std::uint8_t *in = encrypt + 16 * (rounds - r);
        std::uint8_t *out = decrypt + 16 * r;
        for (int c = 0; c < 4; ++c) {
            const std::uint8_t *s = in + 4 * c;
            out[4 * c + 0] = std::uint8_t(multiply(s[0], 14) ^ multiply(s[1], 11) ^ multiply(s[2], 13) ^ multiply(s[3], 9));
            out[4 * c + 1] = std::uint8_t(multiply(s[0], 9) ^ multiply(s[1], 14) ^ multiply(s[2], 11) ^ multiply(s[3], 13));
            out[4 * c + 2] = std::uint8_t(multiply(s[0], 13) ^ multiply(s[1], 9) ^ multiply(s[2], 14) ^ multiply(s[3], 11));
            out[4 * c + 3] = std::uint8_t(multiply(s[0], 11) ^ multiply(s[1], 13) ^ multiply(s[2], 9) ^ multiply(s[3], 14));
        }
    }
}

#if BUZZ_AES_ARMV8
__attribute__((target("aes"))) void AesKey::encryptBlock(const std::uint8_t *in, std::uint8_t *out) const {
    uint8x16_t state = vld1q_u8(in);
    for (int r = 0; r < rounds - 1; ++r)
        state = vaesmcq_u8(vaeseq_u8(state, vld1q_u8(encrypt + 16 * r)));
    state = vaeseq_u8(state, vld1q_u8(encrypt + 16 * (rounds - 1)));
    vst1q_u8(out, veorq_u8(state, vld1q_u8(encrypt + 16 * rounds)));
}

__attribute__((target("aes"))) void AesKey::decryptBlock(const std::uint8_t *in, std::uint8_t *out) const {
    uint8x16_t state = vld1q_u8(in);
    for (int r = 0; r < rounds - 1; ++r)
        state = vaesimcq_u8(vaesdq_u8(state, vld1q_u8(decrypt + 16 * r)));
    state = vaesdq_u8(state, vld1q_u8(decrypt + 16 * (rounds - 1)));
    vst1q_u8(out, veorq_u8(state, vld1q_u8(decrypt + 16 * rounds)));
}
#else
namespace {
std::uint8_t inverseSbox(std::uint8_t value) {
    static std::uint8_t table[256];
    static const bool ready = [] {
        for (int i = 0; i < 256; ++i)
            table[sbox[i]] = std::uint8_t(i);
        return true;
    }();
    (void)ready;
    return table[value];
}

void mixColumns(std::uint8_t *s, bool inverse) {
    for (int c = 0; c < 4; ++c) {
        std::uint8_t *v = s + 4 * c;
        const std::uint8_t a0 = v[0], a1 = v[1], a2 = v[2], a3 = v[3];
        if (!inverse) {
            v[0] = std::uint8_t(multiply(a0, 2) ^ multiply(a1, 3) ^ a2 ^ a3);
            v[1] = std::uint8_t(a0 ^ multiply(a1, 2) ^ multiply(a2, 3) ^ a3);
            v[2] = std::uint8_t(a0 ^ a1 ^ multiply(a2, 2) ^ multiply(a3, 3));
            v[3] = std::uint8_t(multiply(a0, 3) ^ a1 ^ a2 ^ multiply(a3, 2));
        } else {
            v[0] = std::uint8_t(multiply(a0, 14) ^ multiply(a1, 11) ^ multiply(a2, 13) ^ multiply(a3, 9));
            v[1] = std::uint8_t(multiply(a0, 9) ^ multiply(a1, 14) ^ multiply(a2, 11) ^ multiply(a3, 13));
            v[2] = std::uint8_t(multiply(a0, 13) ^ multiply(a1, 9) ^ multiply(a2, 14) ^ multiply(a3, 11));
            v[3] = std::uint8_t(multiply(a0, 11) ^ multiply(a1, 13) ^ multiply(a2, 9) ^ multiply(a3, 14));
        }
    }
}

// State is column-major (byte 4c + r is row r of column c), as in FIPS-197.
void shiftRows(std::uint8_t *s, bool inverse) {
    std::uint8_t t[16];
    for (int c = 0; c < 4; ++c)
        for (int r = 0; r < 4; ++r)
            t[4 * c + r] = inverse ? s[4 * ((c - r + 4) % 4) + r] : s[4 * ((c + r) % 4) + r];
    std::memcpy(s, t, 16);
}

void addKey(std::uint8_t *s, const std::uint8_t *k) {
    for (int i = 0; i < 16; ++i)
        s[i] ^= k[i];
}
} // namespace

void AesKey::encryptBlock(const std::uint8_t *in, std::uint8_t *out) const {
    std::uint8_t s[16];
    std::memcpy(s, in, 16);
    addKey(s, encrypt);
    for (int r = 1; r <= rounds; ++r) {
        for (auto &b : s)
            b = sbox[b];
        shiftRows(s, false);
        if (r != rounds)
            mixColumns(s, false);
        addKey(s, encrypt + 16 * r);
    }
    std::memcpy(out, s, 16);
}

void AesKey::decryptBlock(const std::uint8_t *in, std::uint8_t *out) const {
    // Equivalent inverse cipher with the transformed keys in `decrypt`.
    std::uint8_t s[16];
    std::memcpy(s, in, 16);
    addKey(s, decrypt);
    for (int r = 1; r <= rounds; ++r) {
        for (auto &b : s)
            b = inverseSbox(b);
        shiftRows(s, true);
        if (r != rounds)
            mixColumns(s, true);
        addKey(s, decrypt + 16 * r);
    }
    std::memcpy(out, s, 16);
}
#endif

void aesBuiltin(const std::uint8_t *data, std::uint8_t *output, std::size_t size, const std::uint8_t *key,
                int keyBytes, const std::uint8_t *iv, bool encrypt) {
    const AesKey schedule(key, keyBytes);
    std::uint8_t chain[16];
    if (iv)
        std::memcpy(chain, iv, 16);
    for (std::size_t at = 0; at < size; at += 16) {
        std::uint8_t block[16];
        if (encrypt) {
            std::memcpy(block, data + at, 16);
            if (iv)
                for (int i = 0; i < 16; ++i)
                    block[i] ^= chain[i];
            schedule.encryptBlock(block, output + at);
            if (iv)
                std::memcpy(chain, output + at, 16);
        } else {
            std::uint8_t cipher[16];
            std::memcpy(cipher, data + at, 16);
            schedule.decryptBlock(cipher, block);
            if (iv) {
                for (int i = 0; i < 16; ++i)
                    block[i] ^= chain[i];
                std::memcpy(chain, cipher, 16);
            }
            std::memcpy(output + at, block, 16);
        }
    }
}
} // namespace prepare
