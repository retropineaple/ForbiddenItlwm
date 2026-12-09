// SPDX-License-Identifier: MIT
#include "ScopedKey.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <array>
#include <set>
using ScopedKey::Pair;
extern "C" __attribute__((swiftcall)) Pair EmbeddedFixtureData(const void*,intptr_t);
extern "C" __attribute__((swiftcall)) bool EmbeddedFixtureCheck(Pair,const void*,intptr_t);
extern "C" __attribute__((swiftcall)) void EmbeddedFixtureConsume(Pair);
// Synthetic replay of the two observed shapes. This exercises the real packed
// key primitive; it is not a read of the native service's actual collection.
static void replayMembershipShapes(){
    using Hash=std::array<uint8_t,8>;using Compound=std::array<uint8_t,24>;using Identity=std::array<uint8_t,16>;
    uint8_t oldID[16]{},newID[16]{};oldID[0]=1;newID[0]=2;
    const Hash keyA{{1,2,3,4,5,6,7,8}},keyB{{2,3,4,5,6,7,8,9}},keyC{{3,4,5,6,7,8,9,10}};
    auto compound=[](const Hash&hash,const uint8_t*id){
        auto original=EmbeddedFixtureData(hash.data(),8);Compound result{};
        assert(ScopedKey::pack(original,id,result.data()));EmbeddedFixtureConsume(original);return result;
    };
    auto identity=[](const Hash&hash,const uint8_t*id){
        auto original=EmbeddedFixtureData(hash.data(),8);Identity result{};
        assert(ScopedKey::packIdentity(original,id,result.data()));EmbeddedFixtureConsume(original);return result;
    };
    std::set<Hash> original;std::set<Compound> scoped;std::set<Identity> byID;
    auto found=[&](const Hash&hash,const uint8_t*id){original.insert(hash);scoped.insert(compound(hash,id));byID.insert(identity(hash,id));};
    auto lost=[&](const Hash&hash,const uint8_t*id){original.erase(hash);scoped.erase(compound(hash,id));byID.erase(identity(hash,id));};
    found(keyC,oldID);found(keyC,newID);lost(keyC,oldID);
    assert(original.empty()&&scoped.size()==1&&byID.size()==1); // isolated same-key turnover
    original.clear();scoped.clear();byID.clear();
    found(keyA,oldID);found(keyB,oldID);found(keyC,oldID);found(keyC,newID);lost(keyC,oldID);
    assert(original.size()==2&&scoped.size()==3&&byID.size()==1);
    // Historical other keys can keep a hash-only set nonempty, despite removal
    // of the current key shared by the still-present replacement identifier.
    assert(!original.count(keyC)&&scoped.count(compound(keyC,newID))==1);
    lost(keyC,newID);assert(original.size()==2&&scoped.size()==2&&byID.empty());
    // Duplicate/changed Found for one identity is one presence reference, and
    // an unknown Lost must not remove another identity sharing the same hash.
    found(keyA,oldID);found(keyA,oldID);found(keyB,oldID);assert(byID.size()==1);
    lost(keyB,newID);assert(byID.size()==1);lost(keyC,oldID);assert(byID.empty());
}
int main(){
    replayMembershipShapes();
    for(uintptr_t base: {uintptr_t(0x100000000),uintptr_t(0x114370000)}) {
        assert(ScopedKey::presenceCaller(base+0x41fbe3,base));
        assert(ScopedKey::presenceCaller(base+0x429768,base));
        assert(!ScopedKey::presenceCaller(base+0x49f0ee,base)); // contact check
        assert(!ScopedKey::presenceCaller(base+0x41fbe2,base));
        assert(!ScopedKey::presenceCaller(base-1,base));
    }
    uint8_t bytes[128],uuid[16],out[24],identityOut[16];
    for(unsigned i=0;i<128;++i)bytes[i]=uint8_t(17+i*29);
    for(unsigned i=0;i<16;++i)uuid[i]=uint8_t(255-i*13);
    for(unsigned count=0;count<=128;++count){
        auto data=EmbeddedFixtureData(bytes,count);
        assert(ScopedKey::inlineEight(data)==(count==8));
        std::memset(out,0xcc,sizeof(out));
        std::memset(identityOut,0xcc,sizeof(identityOut));
        assert(ScopedKey::pack(data,uuid,out)==(count==8));
        assert(ScopedKey::packIdentity(data,uuid,identityOut)==(count==8));
        if(count==8){
            assert(std::memcmp(out,uuid,16)==0);
            assert(std::memcmp(out+16,bytes,8)==0);
            assert(std::memcmp(identityOut,uuid,16)==0);
            auto refined=EmbeddedFixtureData(out,24);
            assert(EmbeddedFixtureCheck(refined,out,24));
            EmbeddedFixtureConsume(refined);
        }else {for(auto b:out)assert(b==0xcc);for(auto b:identityOut)assert(b==0xcc);}
        assert(EmbeddedFixtureCheck(data,bytes,count));
        EmbeddedFixtureConsume(data);
    }
    for(unsigned n=0;n<10000;++n){
        bytes[0]=uint8_t(n);auto data=EmbeddedFixtureData(bytes,8);
        assert(ScopedKey::pack(data,uuid,out));
        assert(std::memcmp(out+16,bytes,8)==0);
        EmbeddedFixtureConsume(data);
    }
    assert(!ScopedKey::inlineEight({0,0x4008000000000000ULL}));
    assert(!ScopedKey::inlineEight({0,0x8008000000000000ULL}));
    assert(!ScopedKey::inlineEight({0,0xc008000000000000ULL}));
    uint8_t zeroID[16]{},sentinel[16];std::memset(sentinel,0xcc,16);
    auto eight=EmbeddedFixtureData(bytes,8);assert(!ScopedKey::packIdentity(eight,zeroID,sentinel));
    for(auto b:sentinel)assert(b==0xcc);EmbeddedFixtureConsume(eight);
    puts("Embedded key primitives: real Swift Data lengths 0..128, distinct bytes, 10000 ownership cycles, ASLR caller whitelist, contact-call exclusion and isolated/history-confounded lifetime replays passed");
}
