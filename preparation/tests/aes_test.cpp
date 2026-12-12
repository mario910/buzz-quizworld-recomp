// Known-answer tests of the built-in AES (FIPS-197 C.1/C.3, SP 800-38A F.1/F.2).
#include "aes_builtin.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {
std::vector<std::uint8_t> hex(const char *text) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; text[i] && text[i + 1]; i += 2)
        out.push_back(std::uint8_t(std::stoi(std::string(text + i, 2), nullptr, 16)));
    return out;
}

int failures = 0;

void check(const char *name, const char *key, const char *iv, const char *plain, const char *cipher) {
    const auto k = hex(key), p = hex(plain), c = hex(cipher);
    const auto v = iv ? hex(iv) : std::vector<std::uint8_t>{};
    std::vector<std::uint8_t> out(p.size());
    prepare::aesBuiltin(p.data(), out.data(), p.size(), k.data(), int(k.size()), iv ? v.data() : nullptr, true);
    const bool encrypted = out == c;
    prepare::aesBuiltin(c.data(), out.data(), c.size(), k.data(), int(k.size()), iv ? v.data() : nullptr, false);
    const bool decrypted = out == p;
    // In place, as aesBlock callers may pass aliasing buffers.
    out = c;
    prepare::aesBuiltin(out.data(), out.data(), out.size(), k.data(), int(k.size()), iv ? v.data() : nullptr, false);
    const bool inPlace = out == p;
    if (!encrypted || !decrypted || !inPlace) {
        std::printf("FAIL %s (encrypt %d, decrypt %d, in place %d)\n", name, encrypted, decrypted, inPlace);
        ++failures;
    }
}
} // namespace

int main() {
    check("FIPS-197 AES-128", "000102030405060708090a0b0c0d0e0f", nullptr, "00112233445566778899aabbccddeeff",
          "69c4e0d86a7b0430d8cdb78070b4c55a");
    check("FIPS-197 AES-256", "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f", nullptr,
          "00112233445566778899aabbccddeeff", "8ea2b7ca516745bfeafc49904b496089");
    const char *plain = "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
                        "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710";
    check("SP800-38A ECB-AES128", "2b7e151628aed2a6abf7158809cf4f3c", nullptr, plain,
          "3ad77bb40d7a3660a89ecaf32466ef97f5d3d58503b9699de785895a96fdbaaf"
          "43b1cd7f598ece23881b00e3ed0306887b0c785e27e8ad3f8223207104725dd4");
    check("SP800-38A CBC-AES128", "2b7e151628aed2a6abf7158809cf4f3c", "000102030405060708090a0b0c0d0e0f", plain,
          "7649abac8119b246cee98e9b12e9197d5086cb9b507219ee95db113a917678b2"
          "73bed6b8e3c1743b7116e69e222295163ff1caa1681fac09120eca307586e1a7");
    check("SP800-38A CBC-AES256", "603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4",
          "000102030405060708090a0b0c0d0e0f", plain,
          "f58c4c04d6e5f1ba779eabfb5f7bfbd69cfc4e967edb808d679f777bc6702c7d"
          "39f23369a9d9bacfa530e26304231461b2eb05e2c39be9fcda6c19078c6a9d1b");
    std::printf("%s\n", failures ? "AES tests failed" : "AES tests passed");
    return failures ? 1 : 0;
}
