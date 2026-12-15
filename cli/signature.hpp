#ifndef SIGNATURE_H
#define SIGNATURE_H

#include <string>

// Checks a minisign signature (the contents of a .minisig file) of `data`
// against a minisign Ed25519 public key ("RW..." as printed by `minisign -G -E`).
bool verify_minisign(const std::string &data, const std::string &minisig, const std::string &public_key);

#endif
