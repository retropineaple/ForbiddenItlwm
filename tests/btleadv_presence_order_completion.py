"""Execute the actual candidate USB wrapper, including honest unsent failures."""
from pathlib import Path
import tempfile,subprocess
root=Path(__file__).resolve().parents[1]
prefix=(root/'tests/fixtures/btleadv_presence_usb.cpp').read_text()
source=(root/'BTLEAdvFixup/kern_start.cpp').read_text();a=source.index('struct PresenceOrderRequest {');b=source.index('\nstatic IOReturn patched_device_request(',a);helpers=source[a:b]
program=prefix+helpers+r'''
static uint8_t data[]={0x37,0x20,28,2,3,1,24,23,0xff,0x4c,0,5,18,0x40,1,2,3,0,0,0,0,3,1,2,3,4,5,6,7,8,0};
static IORegistryEntry device,other;static IOService provider;static int ownerCookie,paramCookie,overrideCookie;
static void received(void*owner,void*param,IOReturn status,uint32_t bytes){assert(!locked&&owner==&ownerCookie);++delivered;deliveredStatus=status;deliveredBytes=bytes;deliveredParameter=param;}
static void reset(){assert(!havePending&&!allocations&&!buffers&&presenceWritesPending==0&&device.refs==1&&provider.refs==1);presenceOrderState={};hciOwner=&device;stamp=40000000001ULL;submits=observed=delivered=0;reject=inlineDone=false;expectReplacement=true;returnedStatus=0;allocFail=bufferFail=prepareFail=false;}
static void ack(uint16_t op,uint64_t t){uint8_t e[]={0x0e,4,1,uint8_t(op),uint8_t(op>>8),0};BTLEAdv::notePresenceOrderEvents(presenceOrderState,e,6,t);}
static void setAddress(uint8_t id,uint64_t t){uint8_t b[]={0x35,0x20,7,2,id,2,3,4,5,0x40};BTLEAdv::notePresenceOrderCommand(presenceOrderState,b,10,10,t);ack(0x2035,t+1);}
static BTLEAdv::PresenceOrderPlan initial(){setAddress(1,1);uint8_t p[28]={0x36,0x20,25,2,0x12};p[13]=1;BTLEAdv::notePresenceOrderCommand(presenceOrderState,p,28,28,3);ack(0x2036,4);BTLEAdv::PresenceOrderPlan out{};assert(BTLEAdv::planPresenceOrder(presenceOrderState,data,sizeof data,sizeof data,stamp,out));return out;}
static IOReturn invoke(const BTLEAdv::PresenceOrderPlan&p,bool async=true,bool raw=true,bool withProvider=true,bool error=false){
 StandardUSB::DeviceRequest r;unsigned length=0;IOUSBHostCompletion c{&ownerCookie,received,&paramCookie};IOMemoryDescriptor borrowed;borrowed.bytes.assign(data,data+sizeof data);auto before=borrowed.bytes;uint8_t bytes[sizeof data];memcpy(bytes,data,sizeof data);
 const auto result=submitPresenceOrder(&device,withProvider?&provider:nullptr,r,raw?bytes:nullptr,raw?nullptr:&borrowed,length,async?&c:nullptr,1234,p);
 assert(length==(error?0:sizeof data));assert(!memcmp(bytes,data,sizeof data)&&before==borrowed.bytes&&!borrowed.prepared&&submits==observed);return result;
}
static void drain(IOReturn status=0,uint32_t bytes=31,void*parameter=&paramCookie){assert(havePending);auto c=pending;havePending=false;c.action(c.owner,parameter,status,bytes);}
static BTLEAdv::PresenceOrderPlan mapped(){auto p=initial();expectReplacement=false;assert(invoke(p,false)==0);assert(!allocations&&!buffers&&submits==1&&!p.changed);setAddress(2,stamp+1);stamp+=3;BTLEAdv::PresenceOrderPlan out{};assert(BTLEAdv::planPresenceOrder(presenceOrderState,data,sizeof data,sizeof data,stamp,out)&&out.changed);expectReplacement=true;return out;}
int main(){
 reset();auto p=initial();expectReplacement=false;assert(invoke(p)==0);assert(pending.owner==&ownerCookie&&!allocations&&!buffers);drain(7,11,&overrideCookie);assert(deliveredStatus==7&&deliveredBytes==11&&deliveredParameter==&overrideCookie&&presenceOrderState.stats.USBCompleted==0);
 reset();p=mapped();assert(invoke(p)==0);assert(havePending&&allocations==1&&buffers==1&&provider.refs==2&&device.refs==2);assert(seenBytes==std::vector<uint8_t>(p.replacement,p.replacement+p.length));drain(0,31,&overrideCookie);assert(delivered==1&&deliveredParameter==&overrideCookie&&presenceOrderState.stats.USBCompleted==1&&!presenceOrderState.stats.USBFailed);
 reset();p=mapped();inlineDone=true;assert(invoke(p)==0);assert(delivered==1&&deliveredBytes==19&&!allocations&&!buffers&&presenceOrderState.stats.USBFailed==1);
 reset();p=mapped();assert(invoke(p,false,false,false)==0);assert(!delivered&&!allocations&&!buffers&&presenceOrderState.stats.USBCompleted==1);
 reset();p=mapped();reject=true;assert(invoke(p)==23);assert(!havePending&&!delivered&&!allocations&&!buffers&&presenceOrderState.stats.USBFailed==1);
 reset();p=mapped();returnedStatus=8;assert(invoke(p,false)==8);assert(presenceOrderState.stats.USBFailed==1);
 for(unsigned failure=0;failure<5;++failure){reset();p=mapped();const auto before=submits;allocFail=failure==0;bufferFail=failure==1;prepareFail=failure==2;if(failure==3)presenceWritesPending=4;if(failure==4)setAddress(3,stamp+1);const auto result=invoke(p,true,true,true,true);assert(result!=0&&submits==before&&!havePending&&!delivered&&!allocations&&!buffers&&presenceOrderState.stats.resourceFailed==1);if(failure==3)presenceWritesPending=0;}
 reset();p=initial();hciOwner=&other;expectReplacement=false;assert(invoke(p,true,true,true,true)==kIOReturnNotReady);assert(!submits&&!havePending&&!allocations);
 reset();puts("Actual presence USB wrapper: unchanged direct caller path; immutable transformed native request; async/sync/null-provider/inline/rejection/callback errors; exact owner/parameter/status/count; unsent allocation/prepare/cap/stale failures with NO original fallback or extra commands passed");
}
'''
with tempfile.TemporaryDirectory(prefix='presence-usb-') as d:
 p=Path(d);(p/'test.cpp').write_text(program);subprocess.run(['xcrun','clang++','-std=c++17','-fsanitize=address,undefined','-I',str(root/'BTLEAdvFixup'),str(p/'test.cpp'),'-o',str(p/'test')],check=True);subprocess.run([str(p/'test')],check=True)
