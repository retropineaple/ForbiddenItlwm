// SPDX-License-Identifier: MIT
// Presence-key factory: allocation stays in the target Foundation runtime.
// Authentication/contact callers retain their original return values.
#include "ScopedKey.hpp"
namespace Embedded {
using ScopedKey::Pair;
using Message=void*(*)();
using Bridge=Pair __attribute__((swiftcall)) (void*);
struct Imports {
    Message message;
    void (*release)(void*);
    Bridge *bridge;
    void *stringClass,*uuidClass,*dataClass;
    void *identifier;
    bool (*isKindOfClass)(void*,void*);
    void *(*alloc)(void*);
    void *initWithUUIDString,*getUUIDBytes,*initWithBytesLength;
};
template<class R,class...Args> inline R send(const Imports&i,void* object,void* selector,Args...args){
    return reinterpret_cast<R(*)(void*,void*,Args...)>(i.message)(object,selector,args...);
}
extern "C" __attribute__((noinline)) Pair EmbeddedScopedFactory(const Imports*i,void*device,Pair original){
    // Original inline Data has no heap ownership to release. Unsupported forms
    // preserve their original owned pair, without allocating or messaging.
    if(!device||!ScopedKey::inlineEight(original))return original;
    void *identifier=send<void*>(*i,device,i->identifier);
    if(!identifier||!i->isKindOfClass(identifier,i->stringClass))return original;
    void *uuid=i->alloc(i->uuidClass);
    uuid=send<void*>(*i,uuid,i->initWithUUIDString,identifier);
    if(!uuid)return original;
    uint8_t bytes[ScopedKey::presenceKeySize];
    send<void>(*i,uuid,i->getUUIDBytes,static_cast<void*>(bytes));
#if RECEIVER_IDENTITY_ONLY
    bool nonzero=false;for(unsigned n=0;n<16;++n)nonzero|=bytes[n]!=0;
    if(!nonzero){i->release(uuid);return original;}
#endif
#if !RECEIVER_IDENTITY_ONLY
    std::memcpy(bytes+16,&original.lo,8);
#endif
    i->release(uuid);
    void *object=i->alloc(i->dataClass);
    object=send<void*>(*i,object,i->initWithBytesLength,static_cast<const void*>(bytes),uintptr_t(ScopedKey::presenceKeySize));
    if(!object)return original;
    auto result=i->bridge(object); // owned Swift Data return
    i->release(object); // Foundation bridge retains/copies as needed
    return result;
}
}
