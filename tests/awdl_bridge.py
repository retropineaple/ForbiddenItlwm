"""Actual bridge builder with modeled packet-header allocation semantics.

Tests construction/cleanup, not real IOKit, mbuf allocation or firmware.
"""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
source=(root/'ForbiddenItlwm/AirportItlwmV2.cpp').read_text()
start=source.index('IOReturn AirportItlwm::buildAWDLSyncProbe(')
opening=source.index('{',start)
depth=0
for position in range(opening,len(source)):
    if source[position]=='{': depth+=1
    elif source[position]=='}':
        depth-=1
        if not depth:
            body=source[start:position+1]
            break
else: raise RuntimeError('unterminated buildAWDLSyncProbe')
mi_start=source.index('bool ItlAWDLInterface::buildMITLVs(')
mi_body=source[mi_start:source.index('\nIOReturn ItlAWDLInterface::',mi_start)]
program=r'''
#include <AWDLLocalSchedule.hpp>
#include <AWDLPeerProbe.hpp>
#include <AWDLElection.hpp>
#include <IwmAWDLRoc.hpp>
#include <cassert>
#include <cstring>
#include <cstdio>
static unsigned itlAWDLFixedChannel() { return 6; }
static unsigned itlAWDLChannelClass() { return 0; }
static bool twoStreams;
static bool itlAWDLTwoStreams() { return twoStreams; }
static bool itlAWDLIwmTwoStreamsAdv() { return false; }
static bool itlAWDLIwm80Class() { return false; }
static bool itlAWDLExecPlan(uint8_t *) { return false; }   // off, as without -itlschedadvertise
static bool fakeClockValid;
static ItlAWDL::ElectionAdvert fakeClockAdvert;
static ItlAWDL::Clock fakeClock;
static bool itlAWDLClockState(ItlAWDL::ElectionAdvert *advert, ItlAWDL::Clock *clock) {
    if (!fakeClockValid) return false;
    *advert = fakeClockAdvert;
    *clock = fakeClock;
    return true;
}
static bool (*itlClockStateProvider)(ItlAWDL::ElectionAdvert *, ItlAWDL::Clock *) = itlAWDLClockState;
static volatile uint32_t itlAWDLSelfMetric, itlAWDLSelfCounter, itlAWDLSelfKnown;
static volatile uint32_t itlAWDLSelfElectionId, itlAWDLSelfElectionIdKnown;
static void itlSvcNoteMiBuilt() {}
static void itlAWDLFrameDumpTx(const uint8_t *, size_t, uint64_t) {}   // -itlawdlframedump: off
static volatile uint32_t itlAWDLUmiPending, itlAWDLUmiGo;
static volatile int itlAWDLForceMI, itlAWDLLastBuildMI;
using IOReturn=unsigned;
enum { kIOReturnSuccess=0,kIOReturnBadArgument=1,kIOReturnNotReady=2,
       kIOReturnNoMemory=3,kIOReturnUnsupported=4,kIOReturnError=5,MBUF_DONTWAIT=0 };
#define IONew(T,n) new T[n]
#define IODelete(p,T,n) delete[] p
static void *IOMalloc(size_t length) { return new uint8_t[length]; }
static void IOFree(void *bytes,size_t) { delete[] static_cast<uint8_t *>(bytes); }
struct Packet { uint8_t bytes[2048]; size_t length=0,total=0; bool header=false; unsigned frees=0; };
using mbuf_t=Packet*;
static Packet storage; static bool failAlloc;
static int mbuf_getpacket(int,mbuf_t *p) {
    if(failAlloc) return 1; storage={};storage.header=true;*p=&storage;return 0;
}
static size_t mbuf_maxlen(mbuf_t) { return 2048; }
static void *mbuf_data(mbuf_t p) { return p->bytes; }
static void mbuf_setlen(mbuf_t p,size_t n) { p->length=n; }
static void mbuf_pkthdr_setlen(mbuf_t p,size_t n) { assert(p->header);p->total=n; }
static void mbuf_freem(mbuf_t p) { assert(p && !p->frees);++p->frees; }
struct Loop { bool gated=true; bool inGate() { return gated; } };
static Loop loop; static Loop *_fWorkloop=&loop;
static bool awdlExtendFrames=false;
struct ItlAWDLInterface {
    struct FrameConfiguration {
        struct { unsigned availability_window_length=16,availability_window_period=16,non_election_master=0; } parameters;
        bool hasRequestedTiming=true; uint8_t address[6]={2,0,0,0,0,1};
        size_t templateLength=110; uint8_t staticTLVs[1828]={};
    };
    unsigned references=0; bool ready=true,malformed=false,umi=false,mi=false; unsigned umiNoted=0;
    unsigned umiStatusFailed=0; uint8_t lastUmiChannel=0;
    uint8_t localFrameAddress[6]={2,0,0,0,0,1};
    template<typename... T> void setProperty(T...) {}
    bool buildMITLVs(const uint8_t *,size_t,uint8_t *,size_t,size_t *,const uint8_t *,uint8_t);
    bool copyMasterIndication(uint8_t *out,size_t capacity,size_t *written,
                              const uint8_t *slots, uint8_t channel) {
        if (!mi) return false;
        // Replace the native channel schedule and its two-stream rate TLV.
        uint8_t raw[87]={24,28};
        raw[31]=18; raw[32]=41; raw[40]=6;
        raw[75]=7; raw[76]=9; raw[83]=0xff; raw[84]=0xff;
        return buildMITLVs(raw,sizeof(raw),out,capacity,written,slots,channel);
    }
    bool hasMasterIndication() const { return mi; }
    bool takeUnicastMI(uint8_t *out,size_t cap,size_t *written,uint8_t *peer,uint64_t,const uint8_t* = nullptr,uint8_t channel = 0) {
        if(!umi || cap<4) return false;
        lastUmiChannel=channel;
        out[0]=254; out[1]=1; out[2]=0; out[3]=0; *written=4; memset(peer,0xaa,6); return true;
    }
    void noteUnicastMISent() { assert(references>0); ++umiNoted; }
    void noteUnicastMIStatus(const uint8_t *, bool acked) { assert(references>0); if (!acked) ++umiStatusFailed; }
    void retain() { ++references; } void release() { assert(references);--references; }
    IOReturn copyFrameConfiguration(FrameConfiguration *p) {
        if(!ready) return kIOReturnNotReady;
        *p={};
        p->staticTLVs[0]=malformed?18:24;
        p->staticTLVs[1]=28;
        p->staticTLVs[31]=7;
        p->staticTLVs[32]=9;
        p->staticTLVs[39]=0xff;
        p->staticTLVs[40]=0xff;
        p->staticTLVs[43]=254;
        p->staticTLVs[44]=64;
        return 0;
    }
};
struct AirportItlwm {
    uint16_t awdlProbeSequence=0;
    bool awdlInterfaceTest=true,awdlManagementInputEnabled=true;
    ItlAWDLInterface *fAWDLInterface=nullptr;
    template<typename... T> void setProperty(T...) {}
    IOReturn buildAWDLSyncProbe(mbuf_t*,uint64_t,uint8_t = 0,bool = 0,uint64_t = 0,uint8_t = 0,
                                uint8_t = 0,const uint8_t* = nullptr);
};
'''
program+=body
program+=mi_body
program+=r'''
int main() {
    for(unsigned mode=0;mode<4;++mode) {
        AirportItlwm controller;ItlAWDLInterface interface;controller.fAWDLInterface=&interface;
        interface.ready=mode!=1;interface.malformed=mode==2;failAlloc=mode==3;
        storage={};mbuf_t packet=nullptr;
        const auto status=controller.buildAWDLSyncProbe(&packet,10000000);
        assert(!interface.references);
        if(mode==0) {
            assert(status==0 && packet && packet->header && packet->length==226 && packet->total==226);
            ItlAWDL::ActionFrame decoded;
            assert(ItlAWDL::parseAction(packet->bytes,packet->length,&decoded)==ItlAWDL::ParseResult::Valid);
            assert(decoded.hasSync && decoded.masterChannel==6);
            mbuf_freem(packet);assert(storage.frees==1);
            packet=nullptr;
            assert(controller.buildAWDLSyncProbe(&packet,11000000)==0);
            assert(ItlAWDL::read16(packet->bytes+22)==16);
            mbuf_freem(packet);
        } else assert(status!=0 && !packet && !storage.frees);
    }
    // PSF and MI both advertise the same-channel listener and a single stream,
    // even while the iwx test defaults would advertise two streams.
    constexpr uint8_t channels[] = {6,40,44,48,149};
    twoStreams=true;
    for (uint8_t channel : channels) {
        failAlloc=false;
        AirportItlwm controller;ItlAWDLInterface interface;controller.fAWDLInterface=&interface;
        interface.mi=true;
        for (unsigned frame=0;frame<2;++frame) {
            mbuf_t packet=nullptr;
            assert(controller.buildAWDLSyncProbe(&packet,13000000+100000*frame,channel)==0 && packet);
            ItlAWDL::ActionFrame decoded;
            assert(ItlAWDL::parseAction(packet->bytes,packet->length,&decoded)==ItlAWDL::ParseResult::Valid);
            assert(decoded.hasSync && decoded.masterChannel==channel && decoded.nextChannel==channel);
            assert(decoded.subtype==(frame ? 3 : 0));
            unsigned sequences=0,rates=0;
            for (size_t tlv=40;tlv<packet->length;) {
                const uint8_t *current=packet->bytes+tlv;
                const size_t length=ItlAWDL::read16(current+1);
                if (current[0]==18) {
                    ++sequences;
                    assert(length==41);
                    for (unsigned slot=0;slot<16;++slot) {
                        assert(current[9+slot*2]==channel);
                        assert(current[10+slot*2]==ItlAWDL::globalOperatingClass20(channel));
                    }
                } else if (current[0]==7) {
                    ++rates;
                    assert(length==9 && current[8]==0xff && current[9]==0);
                }
                tlv+=3+length;
            }
            assert(sequences==1 && rates==1 && !interface.references);
            mbuf_freem(packet);
        }
    }
    twoStreams=false;
    // UMI path: interface stays retained across noteUnicastMISent(), and is released on exit.
    {
        failAlloc=false;
        AirportItlwm controller;ItlAWDLInterface interface;controller.fAWDLInterface=&interface;
        interface.umi=true; itlAWDLUmiPending=1; itlAWDLUmiGo=1;
        storage={};mbuf_t packet=nullptr;
        assert(controller.buildAWDLSyncProbe(&packet,12000000)==0 && packet && interface.umiNoted==1);
        assert(!interface.references && interface.lastUmiChannel==0);
        mbuf_freem(packet);
        itlAWDLUmiPending=0; itlAWDLUmiGo=0;
    }
    // iwmChannel = 149 with external election master + clock: TLV 4 master == external Master,
    // TLV 18 channel sequence == ch 149.
    {
        failAlloc=false;
        const uint8_t extMaster[6] = {0x72,0x6d,0x85,0xbd,0x68,0xce};
        const uint8_t extSync[6] = {0x72,0x6d,0x85,0xbd,0x68,0xcf};
        fakeClockValid = true;
        fakeClockAdvert = {};
        memcpy(fakeClockAdvert.master, extMaster, 6);
        memcpy(fakeClockAdvert.sync, extSync, 6);
        fakeClockAdvert.height = 1;
        fakeClockAdvert.masterMetric = 420;
        fakeClockAdvert.masterCounter = 7;
        fakeClock = ItlAWDL::ownClock();
        AirportItlwm controller;ItlAWDLInterface interface;controller.fAWDLInterface=&interface;
        interface.mi=true;
        controller.awdlProbeSequence=1;
        storage={};mbuf_t packet=nullptr;
        assert(controller.buildAWDLSyncProbe(&packet,14000000,149)==0 && packet);
        bool sawMaster=false, sawSeq149=false;
        for (size_t tlv=40;tlv<packet->length;) {
            const uint8_t *current=packet->bytes+tlv;
            const size_t length=ItlAWDL::read16(current+1);
            if (current[0]==4) {
                assert(length>=27 && memcmp(current+3+21,extMaster,6)==0);
                sawMaster=true;
            } else if (current[0]==18) {
                assert(length==41);
                for (unsigned slot=0;slot<16;++slot)
                    assert(current[9+slot*2]==149);
                sawSeq149=true;
            }
            tlv+=3+length;
        }
        assert(sawMaster && sawSeq149 && !interface.references);
        mbuf_freem(packet);
        fakeClockValid = false;
    }
    // iwmChannel = 149 with UMI pending: unicast receiver == umiPeer, umiNoted == 1,
    // and iwmChannel = 149 forwarded to takeUnicastMI.
    {
        failAlloc=false;
        AirportItlwm controller;ItlAWDLInterface interface;controller.fAWDLInterface=&interface;
        interface.umi=true; itlAWDLUmiPending=1; itlAWDLUmiGo=1;
        storage={};mbuf_t packet=nullptr;
        const uint8_t expectedPeer[6] = {0xaa,0xaa,0xaa,0xaa,0xaa,0xaa};
        assert(controller.buildAWDLSyncProbe(&packet,15000000,149)==0 && packet);
        assert(memcmp(packet->bytes+4, expectedPeer, 6)==0);
        assert(interface.umiNoted==1 && interface.lastUmiChannel==149 && !interface.references);
        mbuf_freem(packet);
        // Build failure after takeUnicastMI reports status=false before releasing interface.
        failAlloc=true;
        packet=nullptr;
        assert(controller.buildAWDLSyncProbe(&packet,16000000,149)!=0 && !packet);
        assert(interface.umiStatusFailed==1 && !interface.references);
        failAlloc=false;
        itlAWDLUmiPending=0; itlAWDLUmiGo=0;
    }
    puts("native sync bridge construction/header ownership: passed (host mocks only)");
}
'''
with tempfile.TemporaryDirectory(prefix='awdl-bridge-') as directory:
    src=Path(directory)/'test.cpp';src.write_text(program);exe=Path(directory)/'test'
    subprocess.run(['xcrun','clang++','-std=c++14','-DAIRPORT_WCL','-D__IO80211_TARGET=__MAC_26_0','-DITL_AWDL_NATIVE=1',
        '-I'+str(root/'include'),'-fsanitize=address,undefined',str(src),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
