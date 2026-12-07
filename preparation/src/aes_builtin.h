#pragma once
#include <cstddef>
#include <cstdint>

namespace prepare {
struct AesKey {
    AesKey(const std::uint8_t *key, int bytes); // 16 or 32
    void encryptBlock(const std::uint8_t *in, std::uint8_t *out) const;
    void decryptBlock(const std::uint8_t *in, std::uint8_t *out) const;
    int rounds = 0;
    std::uint8_t encrypt[240] = {}, decrypt[240] = {};
};

// ECB when iv is null, else CBC; size is a multiple of 16; output may alias data.
void aesBuiltin(const std::uint8_t *data, std::uint8_t *output, std::size_t size, const std::uint8_t *key,
                int keyBytes, const std::uint8_t *iv, bool encrypt);
} // namespace prepare
