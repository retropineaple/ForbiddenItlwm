// SPDX-License-Identifier: GPL-3.0-only
#include <BTLEAdvPresenceOrder.hpp>
#include <cassert>
#include <cstdio>
#include <vector>
#include <algorithm>
using namespace BTLEAdv;
using Bytes=std::vector<uint8_t>;
static Bytes packet(){return {0x37,0x20,31,2,3,1,27,2,1,6,23,0xff,0x4c,0,5,18,0x40,1,2,3,0,0,0,0,3,1,1,2,2,3,3,4,4,0};}
static void ack(PresenceOrderState&s,uint16_t op,uint64_t t,uint8_t status=0){uint8_t b[]={0x0e,4,1,uint8_t(op),uint8_t(op>>8),status};notePresenceOrderEvents(s,b,sizeof b,t);}
static void address(PresenceOrderState&s,uint8_t id,uint64_t t,bool accepted=true){uint8_t b[]={0x35,0x20,7,2,id,2,3,4,5,0x40};notePresenceOrderCommand(s,b,sizeof b,sizeof b,t);if(accepted)ack(s,0x2035,t+1);}
static void parameters(PresenceOrderState&s,uint64_t t,uint8_t ownType=1){uint8_t b[28]={0x36,0x20,25,2,0x12};b[13]=ownType;notePresenceOrderCommand(s,b,sizeof b,sizeof b,t);ack(s,0x2036,t+1);}
static PresenceOrderPlan plan(PresenceOrderState&s,const Bytes&b,uint64_t t){PresenceOrderPlan p{};assert(planPresenceOrder(s,b.data(),b.size(),b.size(),t,p));return p;}
static void invariant(const PresenceOrderPlan&p){uint16_t at{};assert(locatePresenceOrder(p.original,p.length,p.length,at)==PresenceOrderFormat::Standard&&at==25&&at==p.offset);uint8_t a[8],b[8];presenceOrderMultiset(p.original+at,a);presenceOrderMultiset(p.replacement+at,b);assert(!memcmp(a,b,8));for(size_t i=0;i<p.length;++i)if(i<at||i>=at+8)assert(p.original[i]==p.replacement[i]);}
int main(){
 auto b=packet();assert(b.size()==34);PresenceOrderState s{};PresenceOrderPlan p{};
 assert(!planPresenceOrder(s,b.data(),b.size(),b.size(),10,p));
 address(s,1,11,false);parameters(s,20);assert(!planPresenceOrder(s,b.data(),b.size(),b.size(),30,p)); // USB intent alone is not confirmation
 ack(s,0x2035,31);p=plan(s,b,40);assert(!p.changed);invariant(p);assert(commitPresenceOrder(s,p,41));
 const auto first=p;
 // Natural new RPA, same original hashes: new presence key differs, all auth,
 // reserved bytes, Flags AD and caller lengths remain bit-for-bit original.
 address(s,2,100);p=plan(s,b,110);assert(p.changed);invariant(p);assert(memcmp(first.replacement+25,p.replacement+25,8));assert(commitPresenceOrder(s,p,111));
 const auto second=p;
 // OS order changes in the SAME RPA: do not create another identity key.
 auto shuffled=b;std::swap(shuffled[25],shuffled[31]);std::swap(shuffled[26],shuffled[32]);
 p=plan(s,shuffled,120);invariant(p);assert(!memcmp(p.replacement+25,second.replacement+25,8));assert(commitPresenceOrder(s,p,121));
 // Quiet autonomous advertising must retain its active key for arbitrarily long
 // idle time. At retirement, the overlap grace starts NOW, not at last write.
 const uint64_t later=10000000000000ULL;address(s,3,later);p=plan(s,b,later+3);assert(memcmp(p.replacement+25,second.replacement+25,8));assert(commitPresenceOrder(s,p,later+4));
 // Reset retires rather than forgetting old keys; actual post-reset RPA/params
 // ACKs are needed. No fake read/credit/status or private service is involved.
 auto third=p;resetPresenceOrder(s,later+5);assert(!planPresenceOrder(s,b.data(),b.size(),b.size(),later+6,p));address(s,4,later+7);parameters(s,later+9);p=plan(s,b,later+11);assert(memcmp(p.replacement+25,third.replacement+25,8));assert(commitPresenceOrder(s,p,later+12));
 // Synthetic regression matching observed bootstrap ordering (not RF evidence):
 // rejected pre-creation address, then data BEFORE replay ACK must not claim a
 // new confirmed identity. Existing pin survives until real address confirmation.
 PresenceOrderState boot{};address(boot,1,1);parameters(boot,3);
 auto old=plan(boot,b,5);assert(commitPresenceOrder(boot,old,6));
 address(boot,2,10,false);ack(boot,0x2035,11,66);
 address(boot,2,12,false);
 auto early=plan(boot,b,13);assert(!memcmp(early.replacement+25,old.replacement+25,8));assert(commitPresenceOrder(boot,early,14));
 ack(boot,0x2035,15);auto confirmed=plan(boot,b,16);
 assert(memcmp(confirmed.replacement+25,old.replacement+25,8));invariant(confirmed);assert(commitPresenceOrder(boot,confirmed,17));
 PresenceOrderState firstBoot{};parameters(firstBoot,20);address(firstBoot,2,22,false);
 assert(!planPresenceOrder(firstBoot,b.data(),b.size(),b.size(),23,p));ack(firstBoot,0x2035,24);
 auto firstConfirmed=plan(firstBoot,b,25);assert(commitPresenceOrder(firstBoot,firstConfirmed,26));
 // Contacts matching under the examined native ANY-hash predicate is invariant
 // for24 original permutations, including first/last-slot membership. This is
 // a model property; it does NOT claim to execute authentication/contacts DB.
 uint8_t order[8]={1,1,2,2,3,3,4,4};unsigned permutations=0;
 do{auto v=b;memcpy(v.data()+25,order,8);auto q=plan(s,v,later+20);invariant(q);assert(!memcmp(q.replacement+25,p.replacement+25,8));for(unsigned wanted=0;wanted<5;++wanted){bool found=false;for(unsigned i=0;i<4;++i)found|=q.replacement[25+i*2]==wanted&&q.replacement[26+i*2]==wanted;assert(found==(wanted>=1&&wanted<=4));}++permutations;}while(nextPresenceOrder(order));assert(permutations==24);
 // Never transform unknown/encrypted layouts, unsupported versions, zero tag,
 // fragment commands, malformed/multiple Apple manufacturer fields or truncation.
 for(size_t i=0;i<b.size();++i){PresenceOrderPlan sentinel{};memset(&sentinel,0xa5,sizeof sentinel);auto before=sentinel;assert(!planPresenceOrder(s,b.data(),i,b.size(),later+30,sentinel));assert(!memcmp(&before,&sentinel,sizeof before));}
 for(unsigned which=0;which<7;++which){auto v=b;if(which==0)v[16]|=0x80;if(which==1)v[24]=4;if(which==2)v[4]=1;if(which==3)v[17]=v[18]=v[19]=0;if(which==4)v[20]=1;if(which==5)v[33]=1;if(which==6)v[15]=17;assert(!planPresenceOrder(s,v.data(),v.size(),v.size(),later+40,p));}
 // Unsigned/altered plans cannot change an auth byte or invent a hash value.
 for(unsigned which=0;which<4;++which){auto q=plan(s,b,later+50);if(which==0)q.replacement[17]^=1;if(which==1)q.replacement[25]^=0x80;if(which==2)q.multiset[0]^=1;if(which==3)++q.offset;assert(!commitPresenceOrder(s,q,later+51));}
 // Late/stale metadata cannot commit a new RPA mapping.
 p=plan(s,b,later+60);address(s,5,later+61);assert(!commitPresenceOrder(s,p,later+63));
 PresenceOrderState failed{};address(failed,1,1,false);ack(failed,0x2035,2,0x12);parameters(failed,3);assert(!planPresenceOrder(failed,b.data(),b.size(),b.size(),5,p));
 PresenceOrderState ambiguous{};address(ambiguous,1,1,false);address(ambiguous,2,2,false);ack(ambiguous,0x2035,3);ack(ambiguous,0x2035,4);parameters(ambiguous,5);assert(!planPresenceOrder(ambiguous,b.data(),b.size(),b.size(),7,p));address(ambiguous,3,8);p=plan(ambiguous,b,10);assert(commitPresenceOrder(ambiguous,p,11));
 // Stale ACK after timeout cannot be assigned to a later command until reset.
 PresenceOrderState timed{};address(timed,1,1,false);ack(timed,0x2035,kPresenceOrderAckNs+2);address(timed,2,kPresenceOrderAckNs+3);parameters(timed,kPresenceOrderAckNs+5);assert(!planPresenceOrder(timed,b.data(),b.size(),b.size(),kPresenceOrderAckNs+7,p));
 // All-equal original hashes provide no distinct permutation: honest fallback.
 PresenceOrderState equal{};auto e=b;for(unsigned i=0;i<8;++i)e[25+i]=1;address(equal,1,1);parameters(equal,3);p=plan(equal,e,5);assert(commitPresenceOrder(equal,p,6));address(equal,2,7);assert(!planPresenceOrder(equal,e.data(),e.size(),e.size(),9,p)&&equal.stats.noOrder==1);
 // Public address / unconfirmed or non-RPA types are outside this mode.
 PresenceOrderState publicMode{};address(publicMode,1,1);parameters(publicMode,3,0);assert(!planPresenceOrder(publicMode,b.data(),b.size(),b.size(),5,p));
 //4! concurrent recent addresses exhaust the finite distinct order space;
 // never invent a fifth hash or silently claim uniqueness in this case.
 PresenceOrderState many{};parameters(many,1);for(unsigned i=1;i<=24;++i){address(many,uint8_t(i),i*10);p=plan(many,b,i*10+2);assert(commitPresenceOrder(many,p,i*10+3));}address(many,25,250);assert(!planPresenceOrder(many,b.data(),b.size(),b.size(),252,p));
 puts("Presence ordering: real unique ACK gates, adjacent-RPA separation, same-RPA pinning, quiet active and reset overlap, original byte/auth/multiset invariants,24 orders, malformed/unknown/stale/error/exhaustion fallback passed; model contacts predicate only, no radio or authentication claim");
}
