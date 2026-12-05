// SPDX-License-Identifier: GPL-3.0-only

#include <BTLEAdvPresenceOrder.hpp>
#include <vector>
#include <cstring>
#include <cstdlib>
#include <cassert>
#include <cstdio>
using IOReturn=int;constexpr int kIOReturnSuccess=0,kIODirectionOut=1,kIOReturnBadArgument=-1,kIOReturnNoResources=-2,kIOReturnNoMemory=-3,kIOReturnNotReady=-4;
static bool locked=false;static void*hciLock=nullptr;static void*presencePublishCall=nullptr;
static void IOLockLock(void*){assert(!locked);locked=true;}static void IOLockUnlock(void*){assert(locked);locked=false;}
static void thread_call_enter(void*){assert(!locked);}
static uint64_t stamp=40000000001ULL;static uint64_t nowNanoseconds(){return stamp;}
static bool allocFail=false,bufferFail=false,prepareFail=false;static unsigned allocations=0,buffers=0;
static void*IOMalloc(size_t n){assert(!locked);if(allocFail)return nullptr;++allocations;return malloc(n);}
static void IOFree(void*p,size_t){assert(!locked&&allocations);--allocations;free(p);}
struct IORegistryEntry{int refs=1;void retain(){assert(!locked);++refs;}void release(){assert(!locked&&refs>1);--refs;}};
struct IOService:IORegistryEntry{};
struct IOMemoryDescriptor{std::vector<uint8_t>bytes;bool prepared=false;virtual~IOMemoryDescriptor()=default;};
struct IOBufferMemoryDescriptor:IOMemoryDescriptor{
 static IOBufferMemoryDescriptor*withBytes(const uint8_t*p,size_t n,int){assert(!locked);if(bufferFail)return nullptr;auto*b=new IOBufferMemoryDescriptor;b->bytes.assign(p,p+n);++buffers;return b;}
 IOReturn prepare(int){assert(!locked&&!prepared);if(prepareFail)return 17;prepared=true;return 0;}
 void complete(int){assert(!locked&&prepared);prepared=false;}
 void release(){assert(!locked&&!prepared&&buffers);--buffers;delete this;}
};
namespace StandardUSB{struct DeviceRequest{uint8_t bmRequestType=0x20,bRequest=0;uint16_t wValue=0,wIndex=0,wLength=31;};}
using ActionFn=void(*)(void*,void*,IOReturn,uint32_t);
struct IOUSBHostCompletion{void*owner;ActionFn action;void*parameter;};
static BTLEAdv::PresenceOrderState presenceOrderState{};static uint32_t presenceWritesPending{};static void*hciOwner=nullptr;
static unsigned submits=0,observed=0,delivered=0;static bool reject=false,inlineDone=false,expectReplacement=true;
static IOReturn returnedStatus=0,deliveredStatus=0;static uint32_t deliveredBytes=0;static void*deliveredParameter=nullptr;
static std::vector<uint8_t>seenBytes;static IOUSBHostCompletion pending{};static bool havePending=false;
static void observePresenceSubmission(void*,const uint8_t*,size_t,size_t){assert(!locked);++observed;}
static IOReturn fakeSubmit(void*,IOService*,StandardUSB::DeviceRequest&r,void*data,IOMemoryDescriptor*d,unsigned int&length,IOUSBHostCompletion*c,uint32_t timeout){
 assert(!locked&&timeout==1234);++submits;assert(r.bmRequestType==0x20&&r.bRequest==0&&r.wValue==0&&r.wIndex==0&&r.wLength==31);
 if(expectReplacement){assert(!data&&d&&d->prepared);seenBytes=d->bytes;}else{assert(data||d);const auto*p=data?static_cast<uint8_t*>(data):d->bytes.data();seenBytes.assign(p,p+r.wLength);}
 length=r.wLength;
 if(reject)return 23;
 if(c){if(inlineDone)c->action(c->owner,c->parameter,returnedStatus,19);else{assert(!havePending);pending=*c;havePending=true;}}
 return returnedStatus;
}
static auto orig_device_request=fakeSubmit;
// Owned USB boundary mocks for the actual advertiser-only wrapper.

#define FunctionCast(fn,original) (original)
