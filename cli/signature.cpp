#include "signature.hpp"

#include <cstdint>
#include <cstring>
#include <sstream>
#include <vector>
#include "../third_party/monocypher/monocypher.h"
#include "../third_party/monocypher/monocypher-ed25519.h"

// Standard base64 with padding. False on any other input.
static bool base64_decode(const std::string &in, std::vector<uint8_t> &out) {
    static const std::string table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    out.clear();
    if (in.size() % 4 != 0) return false;
    for (size_t i = 0; i < in.size(); i += 4) {
        uint32_t n = 0;
        int pad = 0;
        for (size_t j = 0; j < 4; ++j) {
            char c = in[i + j];
            size_t v = 0;
            if (c == '=' && j >= 2 && i + 4 == in.size()) {
                ++pad;
            } else if (pad || (v = table.find(c)) == std::string::npos) {
                return false;
            }
            n = n << 6 | (uint32_t)v;
        }
        out.push_back((uint8_t)(n >> 16));
        if (pad < 2) out.push_back((uint8_t)(n >> 8));
        if (pad < 1) out.push_back((uint8_t)n);
    }
    return true;
}

// minisign formats (https://jedisct1.github.io/minisign/):
//   public key:  base64("Ed" + key id (8) + Ed25519 public key (32))
//   .minisig:    untrusted comment: ...
//                base64("ED" + key id (8) + Ed25519 signature of BLAKE2b-512(data) (64))
//                trusted comment: ...
//                base64(Ed25519 signature of (signature + trusted comment) (64))
bool verify_minisign(const std::string &data, const std::string &minisig, const std::string &public_key) {
    std::vector<uint8_t> pk, sig, global_sig;
    if (!base64_decode(public_key, pk) || pk.size() != 42 || pk[0] != 'E' || pk[1] != 'd') return false;

    std::vector<std::string> lines;
    std::istringstream ss(minisig);
    std::string line;
    while (std::getline(ss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    const std::string trusted_prefix = "trusted comment: ";
    if (lines.size() < 4 || lines[2].rfind(trusted_prefix, 0) != 0) return false;

    // only prehashed signatures, the default since minisign 0.11
    if (!base64_decode(lines[1], sig) || sig.size() != 74 || sig[0] != 'E' || sig[1] != 'D') return false;
    if (std::memcmp(&sig[2], &pk[2], 8) != 0) return false; // signed with another key
    if (!base64_decode(lines[3], global_sig) || global_sig.size() != 64) return false;

    uint8_t hash[64];
    crypto_blake2b(hash, sizeof hash, (const uint8_t *)data.data(), data.size());
    if (crypto_ed25519_check(&sig[10], &pk[10], hash, sizeof hash) != 0) return false;

    std::string signed_comment((const char *)&sig[10], 64);
    signed_comment += lines[2].substr(trusted_prefix.size());
    return crypto_ed25519_check(global_sig.data(), &pk[10], (const uint8_t *)signed_comment.data(),
                                signed_comment.size()) == 0;
}
