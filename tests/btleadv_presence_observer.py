"""Run actual opt-in metadata/capture helpers with owned descriptor mocks."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
s=(root/'BTLEAdvFixup/kern_start.cpp').read_text()
a=s.index('static void observePresenceSubmission(');b=s.index('// APFS\'s check of file data',a)
helpers=s[a:b]
prefix=r'''
#include <BTLEAdvPresenceOrder.hpp>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>
using IOReturn=int;
constexpr int kIOReturnSuccess=0,kIODirectionIn=1,kIODirectionOut=2;
static bool presenceOrderEnabled=false,locked=false;
static unsigned lockCalls=0,publishes=0;
static void*hciLock=nullptr,*hciOwner=reinterpret_cast<void*>(1),*presencePublishCall=nullptr;
static BTLEAdv::PresenceOrderState presenceOrderState{};
static uint64_t stamp=10;
static uint64_t nowNanoseconds(){return ++stamp;}
static void IOLockLock(void*){assert(!locked);locked=true;++lockCalls;}
static void IOLockUnlock(void*){assert(locked);locked=false;}
static void thread_call_enter(void*){assert(!locked);++publishes;}
struct IOMemoryDescriptor{
 std::vector<uint8_t>bytes;bool failPrepare=false,shortRead=false,held=false;
 unsigned prepares=0,completes=0,reads=0;
 size_t getLength(){return bytes.size();}
 int prepare(int){assert(!locked&&!held);++prepares;if(failPrepare)return 1;held=true;return 0;}
 size_t readBytes(size_t at,void*out,size_t n){assert(!locked&&held&&at+n<=bytes.size());++reads;if(shortRead){memcpy(out,bytes.data()+at,n-1);return n-1;}memcpy(out,bytes.data()+at,n);return n;}
 void complete(int){assert(!locked&&held);held=false;++completes;}
};
namespace StandardUSB{struct DeviceRequest{uint16_t wLength=10;};}
'''
program=prefix+helpers+r'''
static IOMemoryDescriptor event(uint16_t op=0x2035){IOMemoryDescriptor d;d.bytes={0x0e,4,1,uint8_t(op),uint8_t(op>>8),0};return d;}
static void address(uint8_t id=1){uint8_t b[]={0x35,0x20,7,2,id,2,3,4,5,0x40};observePresenceSubmission(hciOwner,b,10,10);}
int main(){
 // Flag-off calls do not copy or wire a descriptor, lock state, publish or submit.
 IOMemoryDescriptor d;d.bytes.assign(10,0);StandardUSB::DeviceRequest r;uint8_t out[258]{};
 assert(!capturePresenceData(nullptr,0,r,nullptr,&d,out,sizeof out));
 observePresenceSubmission(hciOwner,nullptr,0,0);invalidatePresenceObservation();
 assert(!d.prepares&&!d.reads&&!lockCalls&&!publishes);
 presenceOrderEnabled=true;address();auto epoch=presenceOrderState.epoch;
 auto ack=event();const auto original=ack.bytes;observePresenceEvents(&ack,0,6,epoch);
 assert(presenceOrderState.sets[2].addressKnown&&ack.bytes==original&&ack.prepares==1&&ack.completes==1&&!ack.held);
 const auto beforeForeignFailure=presenceOrderState.epoch;
 invalidatePresenceObservation(0,reinterpret_cast<void*>(2));
 assert(presenceOrderState.epoch==beforeForeignFailure&&presenceOrderState.sets[2].addressKnown);
 // A completion submitted in an old state cannot confirm a replacement context.
 address(2);auto late=event();observePresenceEvents(&late,0,6,epoch-1);
 assert(presenceOrderState.sets[2].address[0]==1&&presenceOrderState.sets[2].pending==1);
 // Failed/short/oversized reads invalidate knowledge, without editing caller data.
 for(unsigned failure=0;failure<4;++failure){
  presenceOrderState={};address();auto e=event();e.failPrepare=failure==0;e.shortRead=failure==1;if(failure==2)e.bytes.resize(513);
  const auto before=e.bytes;const auto oldEpoch=presenceOrderState.epoch;
  observePresenceEvents(&e,failure==3?9:0,failure==2?513:6,oldEpoch);
  assert(presenceOrderState.epoch>oldEpoch&&!presenceOrderState.sets[2].addressKnown&&e.bytes==before&&!e.held);
  assert(e.completes==(failure==1?1U:0U));
 }
 // Complete AD data is copied independently; fragmented/short capture never
 // claims a successful buffer copy. Only the planner can decide its format.
 uint8_t p[]={0x37,0x20,7,2,3,1,3,2,1,6};r.wLength=sizeof p;d={};d.bytes.assign(p,p+sizeof p);
 assert(capturePresenceData(p,3,r,nullptr,&d,out,sizeof out)==sizeof p&&!memcmp(out,p,sizeof p));
 assert(d.prepares==1&&d.completes==1&&!d.held);
 d.shortRead=true;assert(!capturePresenceData(p,3,r,nullptr,&d,out,sizeof out)&&d.prepares==2&&d.completes==2&&!d.held);
 d.failPrepare=true;assert(!capturePresenceData(p,3,r,nullptr,&d,out,sizeof out)&&d.completes==2&&!d.held);
 r.wLength=259;assert(!capturePresenceData(p,3,r,nullptr,&d,out,sizeof out));
 puts("Actual advertiser observation: flag-off zero copies/locks/publication, real ACK gate, epoch isolation, balanced descriptor holds and fail-closed reads passed");
}
'''
with tempfile.TemporaryDirectory(prefix='presence-observer-') as d:
 p=Path(d);(p/'test.cpp').write_text(program)
 subprocess.run(['xcrun','clang++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'BTLEAdvFixup'),str(p/'test.cpp'),'-o',str(p/'test')],check=True)
 subprocess.run([str(p/'test')],check=True)
