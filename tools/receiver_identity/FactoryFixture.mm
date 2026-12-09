// SPDX-License-Identifier: MIT
#import <Foundation/Foundation.h>
#import <objc/message.h>
#include "ScopedFactory.cpp"
#include <cassert>
#include <cstdio>
extern "C" __attribute__((swiftcall)) ScopedKey::Pair EmbeddedFixtureData(const void*,intptr_t);
extern "C" __attribute__((swiftcall)) bool EmbeddedFixtureCheck(ScopedKey::Pair,const void*,intptr_t);
extern "C" __attribute__((swiftcall)) void EmbeddedFixtureConsume(ScopedKey::Pair);
extern "C" __attribute__((swiftcall)) ScopedKey::Pair EmbeddedFixtureBridge(void*);
@interface EmbeddedDevice:NSObject
@property(strong) id identifier;
@end
@implementation EmbeddedDevice
@end
static bool kindOfClass(void*p,void*c){return [(id)p isKindOfClass:(Class)c];}
static void *allocate(void*c){return [(Class)c alloc];}
static void releaseOwned(void*p){[(id)p release];}
int main(){@autoreleasepool{
    Embedded::Imports i{reinterpret_cast<Embedded::Message>(objc_msgSend),releaseOwned,EmbeddedFixtureBridge,
      [NSString class],[NSUUID class],[NSData class],@selector(identifier),kindOfClass,
      allocate,@selector(initWithUUIDString:),@selector(getUUIDBytes:),@selector(initWithBytes:length:)};
    EmbeddedDevice *d=[EmbeddedDevice new];
    uint8_t originalBytes[128],expected[24];for(unsigned n=0;n<128;++n)originalBytes[n]=uint8_t(n*17+3);
    for(unsigned n=0;n<10000;++n){@autoreleasepool{
        NSUUID*u=[NSUUID UUID];d.identifier=[u UUIDString];[u getUUIDBytes:expected];
        originalBytes[0]=uint8_t(n);std::memcpy(expected+16,originalBytes,8);
        auto original=EmbeddedFixtureData(originalBytes,8);
        auto result=Embedded::EmbeddedScopedFactory(&i,d,original);
        assert(EmbeddedFixtureCheck(result,expected,ScopedKey::presenceKeySize));EmbeddedFixtureConsume(result);
    }}
    for(id bad in @[@"invalid",@42,[NSNull null]]){
        d.identifier=bad;auto original=EmbeddedFixtureData(originalBytes,8);
        auto result=Embedded::EmbeddedScopedFactory(&i,d,original);
        assert(result.lo==original.lo&&result.hi==original.hi);EmbeddedFixtureConsume(result);
    }
    d.identifier=nil;auto original=EmbeddedFixtureData(originalBytes,8);
    auto result=Embedded::EmbeddedScopedFactory(&i,d,original);assert(result.lo==original.lo&&result.hi==original.hi);EmbeddedFixtureConsume(result);
    d.identifier=@"11111111-2222-3333-4444-555555555555";
#if RECEIVER_IDENTITY_ONLY
    d.identifier=@"00000000-0000-0000-0000-000000000000";
    auto zeroOriginal=EmbeddedFixtureData(originalBytes,8);
    auto zeroResult=Embedded::EmbeddedScopedFactory(&i,d,zeroOriginal);
    assert(zeroOriginal.lo==zeroResult.lo&&zeroOriginal.hi==zeroResult.hi);EmbeddedFixtureConsume(zeroResult);
    d.identifier=@"11111111-2222-3333-4444-555555555555";
    NSUUID *fixed=[[NSUUID alloc]initWithUUIDString:d.identifier];[fixed getUUIDBytes:expected];[fixed release];
    for(unsigned n=0;n<256;++n){
        originalBytes[0]=uint8_t(n);auto original=EmbeddedFixtureData(originalBytes,8);
        auto changed=Embedded::EmbeddedScopedFactory(&i,d,original);
        assert(EmbeddedFixtureCheck(changed,expected,16));EmbeddedFixtureConsume(changed);
    }
#endif
    for(unsigned count=0;count<=128;++count){if(count==8)continue;
        auto original=EmbeddedFixtureData(originalBytes,count);
        auto result=Embedded::EmbeddedScopedFactory(&i,d,original);
        assert(result.lo==original.lo&&result.hi==original.hi);
        assert(EmbeddedFixtureCheck(result,originalBytes,count));EmbeddedFixtureConsume(result);
    }
    [d release];
    printf("Compact Foundation factory: 10000 real UUID+Data%zu bridged returns, malformed IDs, nil and unsupported Data lengths passed\n",ScopedKey::presenceKeySize);
}}
