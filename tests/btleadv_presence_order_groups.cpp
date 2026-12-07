// SPDX-License-Identifier: GPL-3.0-only
// Completion events do not echo handles. Confirm a closed distinct-handle group
// only after ALL its real completions succeed; never assign events by FIFO.
#include <BTLEAdvPresenceOrder.hpp>
#include <cassert>
#include <cstdio>
#include <vector>
using namespace BTLEAdv;
using Bytes=std::vector<uint8_t>;
static Bytes data(uint8_t h=2){return {0x37,0x20,31,h,3,1,27,2,1,6,23,0xff,0x4c,0,5,18,0x40,1,2,3,0,0,0,0,3,1,1,2,2,3,3,4,4,0};}
static void ack(PresenceOrderState&s,uint16_t op,uint64_t t,uint8_t status=0){uint8_t e[]={0x0e,4,1,uint8_t(op),uint8_t(op>>8),status};notePresenceOrderEvents(s,e,6,t);}
static void sendAddress(PresenceOrderState&s,uint8_t h,uint8_t id,uint64_t t){uint8_t b[]={0x35,0x20,7,h,id,2,3,4,5,0x40};notePresenceOrderCommand(s,b,10,10,t);}
static void parameters(PresenceOrderState&s,uint8_t h,uint64_t t){uint8_t b[28]={0x36,0x20,25,h,0x12};b[13]=1;notePresenceOrderCommand(s,b,28,28,t);ack(s,0x2036,t+1);}
static PresenceOrderState seed(){PresenceOrderState s{};sendAddress(s,0,1,1);ack(s,0x2035,2);parameters(s,0,3);sendAddress(s,2,1,5);ack(s,0x2035,6);parameters(s,2,7);auto b=data();PresenceOrderPlan p{};assert(planPresenceOrder(s,b.data(),b.size(),b.size(),9,p));assert(commitPresenceOrder(s,p,10));return s;}
int main(){
 auto s=seed();sendAddress(s,0,2,20);sendAddress(s,2,2,21);
 ack(s,0x2035,22);assert(s.sets[2].address[0]==1); // One event proves no specific member.
 ack(s,0x2035,23);assert(s.sets[0].addressKnown&&s.sets[2].addressKnown);assert(s.sets[0].address[0]==2&&s.sets[2].address[0]==2);assert(s.stats.groupsConfirmed==1&&s.stats.groupCommandsConfirmed==2);
 auto b=data();PresenceOrderPlan p{};assert(planPresenceOrder(s,b.data(),b.size(),b.size(),24,p));assert(p.changed);assert(commitPresenceOrder(s,p,25));
 // Distinct target values are also safe only as an ALL-success set of effects.
 s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);ack(s,0x2035,22);ack(s,0x2035,23);assert(s.sets[0].address[0]==2&&s.sets[2].address[0]==3);
 // A single failed or non-Complete event cannot identify the successful member.
 for(unsigned bad=0;bad<3;++bad){s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);
  if(bad==0)ack(s,0x2035,22,0x12);else if(bad==1){uint8_t e[]={0x0f,4,0,1,0x35,0x20};notePresenceOrderEvents(s,e,6,22);}else ack(s,0x2035,kPresenceOrderAckNs+22);
  ack(s,0x2035,bad==2?kPresenceOrderAckNs+23:23);assert(!s.sets[0].addressKnown&&!s.sets[2].addressKnown);
 }
 // Multiple writes to the SAME handle do not form commuting effects.
 s=seed();sendAddress(s,2,2,20);sendAddress(s,2,3,21);ack(s,0x2035,22);ack(s,0x2035,23);assert(!s.sets[2].addressKnown);
 // A new command after a completion has begun makes group membership uncertain.
 s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);ack(s,0x2035,22);sendAddress(s,3,4,23);ack(s,0x2035,24);ack(s,0x2035,25);assert(!s.sets[0].addressKnown&&!s.sets[2].addressKnown&&!s.sets[3].addressKnown);
 // Generation changes (e.g. accepted conflicting metadata) invalidate the group.
 s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);ack(s,0x2035,22);++s.sets[2].generation;ack(s,0x2035,23);assert(!s.sets[0].addressKnown&&!s.sets[2].addressKnown);
 // A three-member closed group stays unconfirmed until the last real event.
 s=seed();for(uint8_t h=3;h<6;++h)sendAddress(s,h,uint8_t(h+1),20+h);
 ack(s,0x2035,30);ack(s,0x2035,31);for(uint8_t h=3;h<6;++h)assert(!s.sets[h].addressKnown);
 ack(s,0x2035,32);for(uint8_t h=3;h<6;++h)assert(s.sets[h].addressKnown&&s.sets[h].address[0]==h+1);
 // Parameter groups have the same cardinality proof, with no handle-bearing ACK.
 PresenceOrderState params{};for(uint8_t h=0;h<2;++h){uint8_t q[28]={0x36,0x20,25,h,0x12};q[13]=1;notePresenceOrderCommand(params,q,28,28,20+h);}
 ack(params,0x2036,22);assert(!params.sets[0].parametersKnown&&!params.sets[1].parametersKnown);
 ack(params,0x2036,23);assert(params.sets[0].parametersKnown&&params.sets[1].parametersKnown&&params.stats.groupsConfirmed==1);
 // Accepted set removal during the group cannot resurrect a removed set.
 s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);ack(s,0x2035,22);
 uint8_t remove[]={0x3c,0x20,1,2};notePresenceOrderCommand(s,remove,4,4,23);ack(s,0x203c,24);ack(s,0x2035,25);assert(!s.sets[0].addressKnown&&!s.sets[2].addressKnown&&s.blocked);
 // Capacity loss means at least one command is untracked; no group proof.
 PresenceOrderState full{};for(uint8_t h=0;h<=kPresenceOrderPending;++h)sendAddress(full,h,uint8_t(h+1),30+h);
 for(unsigned i=0;i<=kPresenceOrderPending;++i)ack(full,0x2035,60+i);
 assert(full.blocked&&full.stats.groupsConfirmed==0);for(unsigned h=0;h<=kPresenceOrderPending;++h)assert(!full.sets[h].addressKnown);
 // Reset/unsolicited extra events never provide a completion for a later command.
 s=seed();sendAddress(s,0,2,20);sendAddress(s,2,3,21);resetPresenceOrder(s,22);ack(s,0x2035,23);assert(!s.sets[0].addressKnown&&!s.sets[2].addressKnown&&s.blocked);
 puts("Closed distinct-handle metadata groups: all-success proof, no FIFO attribution, real final completion gate, stale/failure/status/member/generation/reset rejection passed");
}
