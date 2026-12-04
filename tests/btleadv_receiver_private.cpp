// SPDX-License-Identifier: GPL-3.0-only
#include "../BTLEAdvFixup/BTLEAdvReceiverPrivate.hpp"
#include "../BTLEAdvFixup/BTLEAdvReceiverIdentityPayload.hpp"
#include <array>
#include <cassert>
#include <cstdio>
using Page=std::array<uint8_t,4096>;
struct Model{
 Page fileA{},fileB{},a{},b{};unsigned pa=5,pb=5,operations=0,fail=0;bool persistent=false,hasA=false,hasB=false;
 const uint8_t*payload(){return BTLEAdv::kReceiverIdentityPayload;}
 size_t payloadSize(){return sizeof(BTLEAdv::kReceiverIdentityPayload);}
 static constexpr uint64_t base=0x100000000,A=base+0x769000,B=base+0x49e000;
 Model(){for(unsigned i=0;i<4096;++i)fileA[i]=fileB[i]=uint8_t(i*7+1);for(unsigned i=0;i<1024;++i)fileA[0x8d0+i]=0;
  const uint8_t entry[]={0x55,0x48,0x89,0xe5,0x41,0x57};memcpy(fileB.data()+0xf60,entry,6);a=fileA;b=fileB;}
 bool error(){++operations;return fail&&(operations==fail||(persistent&&operations>=fail));}
 Page& page(uint64_t at){return at>=A&&at<A+4096?a:b;}
 uint64_t address(uint64_t at){return at>=A&&at<A+4096?A:B;}
 int read(uint64_t at,void*dst,size_t n){if(error())return 17;assert(at>=address(at)&&at-address(at)+n<=4096);memcpy(dst,page(at).data()+at-address(at),n);return 0;}
 int write(uint64_t at,const void*src,size_t n){assert((address(at)==A?pa:pb)==3);assert(address(at)==A?hasA:hasB);bool failed=error();memcpy(page(at).data()+at-address(at),src,failed?n/2:n);return failed?17:0;}
 int protect(uint64_t at,unsigned bits){assert(bits==19||bits==5);if(error())return 17;
  if(bits==19&&at==B){assert(pa==5);assert(!memcmp(a.data()+0x8d0,payload(),payloadSize())||a==fileA);}
  if(at==A){pa=bits&7;hasA=true;}else{assert(at==B);pb=bits&7;hasB=true;}return 0;}
 bool rx(uint64_t at){if(error())return false;return (at==A?pa:pb)==5;}
 BTLEAdv::PrivateResult run(){BTLEAdv::PrivateScratch s;return BTLEAdv::installReceiverPrivate(base,s,[&](uint64_t at,void*p,size_t n){return read(at,p,n);},[&](uint64_t at,const void*p,size_t n){return write(at,p,n);},[&](uint64_t at,unsigned bits){return protect(at,bits);},[&](uint64_t at){return rx(at);},payload(),payloadSize());}
};
int main(){using namespace BTLEAdv;
 Model good;const auto beforeA=good.fileA,beforeB=good.fileB;assert(good.run()==PrivateResult::Installed);unsigned steps=good.operations;
 assert(good.pa==5&&good.pb==5&&good.fileA==beforeA&&good.fileB==beforeB);assert(good.run()==PrivateResult::AlreadyInstalled);
 for(unsigned n=1;n<=steps;++n){Model m;m.fail=n;auto r=m.run();assert(r!=PrivateResult::Fatal&&r!=PrivateResult::Installed);assert(m.a==m.fileA&&m.b==m.fileB&&m.pa==5&&m.pb==5);}
 unsigned fatals=0;for(unsigned n=1;n<=steps;++n){Model m;m.fail=n;m.persistent=true;auto r=m.run();if(r==PrivateResult::Fatal)++fatals;assert(m.fileA==beforeA&&m.fileB==beforeB);}
 assert(fatals>0);
 Model bad;bad.a[0x8d0]=1;assert(bad.run()==PrivateResult::Rejected);assert(!bad.hasA&&!bad.hasB);
 printf("Private receiver transaction: native COW model, %u fault points (including partial writes), rollback/fatal distinction, payload RX before entry, private-only writes, original file views, idempotence and byte guards passed\n",steps);
}
