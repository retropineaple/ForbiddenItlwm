// SPDX-License-Identifier: GPL-3.0-only
// Per-map native COW transaction. No vnode page, signing flag or validator edits.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "BTLEAdvReceiverIdentityPayload.hpp"
namespace BTLEAdv {
enum class PrivateResult:uint32_t { Installed,AlreadyInstalled,Rejected,ReadError,ProtectionRefused,RolledBack,Fatal };
struct PrivateScratch { uint8_t payload[4096],entry[4096],check[4096]; };
constexpr size_t kPrivatePayloadCapacity=1024;
// Native protection bits: READ=1 WRITE=2 EXECUTE=4 COPY=16. RW and RX are
// separate phases; no W+X request and no maximum-protection change is permitted.
template<class Read,class Write,class Protect,class IsRX>
PrivateResult installReceiverPrivate(uint64_t base,PrivateScratch&s,Read read,Write write,Protect protect,IsRX rx,
                                    const uint8_t*payload=kReceiverIdentityPayload,size_t payloadSize=sizeof(kReceiverIdentityPayload)){
    constexpr uint64_t tail=0x76d000,entry=0x4a2000;
    constexpr size_t at=0x8d0,helper=0xf60;
    static_assert(at+kPrivatePayloadCapacity<=4096,"Private payload exceeds audited page");
    if(!payload||!payloadSize||payloadSize>kPrivatePayloadCapacity||!base||base>UINT64_MAX-tail-4096)return PrivateResult::Rejected;
    const uint64_t a=base+tail-0x4000,b=base+entry-0x4000;
    if((a&4095)||(b&4095)||!rx(a)||!rx(b))return PrivateResult::Rejected;
    if(read(a,s.payload,4096)||read(b,s.entry,4096))return PrivateResult::ReadError;
    const int32_t delta=int32_t(0x7698d0)-int32_t(0x49ef60+5);
    uint8_t jump[]={0xe9,0,0,0,0,0x90};memcpy(jump+1,&delta,4);
    static constexpr uint8_t original[]={0x55,0x48,0x89,0xe5,0x41,0x57};
    bool zero=true;for(size_t i=0;i<kPrivatePayloadCapacity;++i)zero&=s.payload[at+i]==0;
    bool payloadMatches=!memcmp(s.payload+at,payload,payloadSize);
    for(size_t i=payloadSize;i<kPrivatePayloadCapacity;++i)payloadMatches&=s.payload[at+i]==0;
    if(payloadMatches&&!memcmp(s.entry+helper,jump,6))return PrivateResult::AlreadyInstalled;
    if(!zero||memcmp(s.entry+helper,original,6))return PrivateResult::Rejected;
    auto unchanged=[&](uint64_t address,const uint8_t*before){
        return rx(address)&&!read(address,s.check,4096)&&!memcmp(s.check,before,4096);
    };
    auto restore=[&](uint64_t address,const uint8_t*before){
        if(unchanged(address,before))return true;
        if(protect(address,19)||write(address,before,4096)||protect(address,5))return false;
        return unchanged(address,before);
    };
    auto rollback=[&](){
        // Restore entry first so it cannot reference a withdrawn payload.
        const bool entryOK=restore(b,s.entry),payloadOK=restore(a,s.payload);
        return entryOK&&payloadOK?PrivateResult::RolledBack:PrivateResult::Fatal;
    };
    auto matches=[&](uint64_t address,const uint8_t*before,size_t offset,const uint8_t*patch,size_t length){
        if(!rx(address)||read(address,s.check,4096))return false;
        for(size_t i=0;i<4096;++i)
            if(s.check[i]!=(i>=offset&&i-offset<length?patch[i-offset]:before[i]))return false;
        return true;
    };
    if(protect(a,19))return unchanged(a,s.payload)&&unchanged(b,s.entry)?PrivateResult::ProtectionRefused:rollback();
    if(write(a+at,payload,payloadSize)||protect(a,5)||
       !matches(a,s.payload,at,payload,payloadSize))return rollback();
    // RX payload bytes are confirmed before the helper page becomes writable.
    if(protect(b,19)||write(b+helper,jump,6)||protect(b,5)||!matches(b,s.entry,helper,jump,6))return rollback();
    return PrivateResult::Installed;
}
}
