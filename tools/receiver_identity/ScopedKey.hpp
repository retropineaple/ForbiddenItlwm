// SPDX-License-Identifier: MIT
// Fixture primitives for the exact-build embedded adapter.
#pragma once
#include <cstdint>
#include <cstring>
namespace ScopedKey {
#ifndef RECEIVER_IDENTITY_ONLY
#define RECEIVER_IDENTITY_ONLY 0
#endif
constexpr size_t presenceKeySize=RECEIVER_IDENTITY_ONLY?16:24;
struct Pair { uintptr_t lo,hi; };
// The shared helper is also used by authentication/contact code. Only the two
// audited presence-collection return PCs may ever select the refined key.
inline bool presenceCaller(uintptr_t returnPC,uintptr_t imageBase) {
    if(returnPC<imageBase)return false;
    const auto offset=returnPC-imageBase;
    return offset==0x41fbe3 || offset==0x429768;
}
// Restrict the compact path to Foundation's observed inline 8-byte encoding.
// Every other Data representation must retain the original owned return pair.
inline bool inlineEight(Pair data) { return data.hi==UINT64_C(0x0008000000000000); }
inline bool pack(Pair original,const uint8_t uuid[16],uint8_t output[24]) {
    if(!uuid||!output||!inlineEight(original))return false;
    std::memcpy(output,uuid,16);
    std::memcpy(output+16,&original.lo,8);
    return true;
}
// Presence is a set of eligible callback identities, not of every hash version
// each identity has advertised. Authentication callers never select this key.
inline bool packIdentity(Pair original,const uint8_t uuid[16],uint8_t output[16]) {
    if(!uuid||!output||!inlineEight(original))return false;
    bool nonzero=false;for(unsigned i=0;i<16;++i)nonzero|=uuid[i]!=0;
    if(!nonzero)return false;
    std::memcpy(output,uuid,16);return true;
}
}
