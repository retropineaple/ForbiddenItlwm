// SPDX-License-Identifier: GPL-3.0-only
// Owned mocks for the actual opt-in route and startup transaction below.
#include <BTLEAdvReceiverPrivate.hpp>
#include <BTLEAdvReceiverProfile.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <cstdint>
#include <limits.h>
#include <signal.h>
#include <string>
#include <map>
#include <vector>
using task_t=void*;using thread_t=void*;using proc_t=void*;using vnode_t=void*;
using vm_map_address_t=uint64_t;using vm_map_offset_t=uint64_t;using mach_vm_address_t=uint64_t;
using vm_size_t=size_t;using mach_vm_size_t=size_t;using boolean_t=int;using vm_prot_t=int;using kern_return_t=int;
using thread_call_param_t=void*;using thread_call_t=void*;
constexpr int FALSE=0,VM_PROT_READ=1,VM_PROT_WRITE=2,VM_PROT_EXECUTE=4;
struct IOLock{};
static bool locked=false,asked=false,lockFail=false,workerFail=false,scratchFail=false,routeFail=false;
static unsigned lockAlloc=0,workers=0,lookups=0,routes=0,scratchAlloc=0,scratchLive=0,originalCalls=0,published=0,signals=0;
static std::string missingSymbol;
static char osBuild[32]="25G342";
static IOLock*IOLockAlloc(){++lockAlloc;return lockFail?nullptr:new IOLock;}
static void IOLockFree(IOLock*p){assert(!locked);delete p;}
static void IOLockLock(IOLock*){assert(!locked);locked=true;}
static void IOLockUnlock(IOLock*){assert(locked);locked=false;}
static void*IOMalloc(size_t n){++scratchAlloc;if(scratchFail)return nullptr;++scratchLive;return calloc(1,n);}
static void IOFree(void*p,size_t){assert(scratchLive);--scratchLive;free(p);}
static thread_call_t thread_call_allocate(void(*)(void*,void*),void*){++workers;return workerFail?nullptr:reinterpret_cast<void*>(1);}
static void thread_call_enter(void*){assert(!locked);++published;}
static bool checkKernelArgument(const char*s){assert(!strcmp(s,"-btleadvreceiveridentity"));return asked;}
struct IORegistryEntry{
 std::map<std::string,std::string>properties;
 static IORegistryEntry*getRegistryRoot(){static IORegistryEntry r;return &r;}
 void setProperty(const char*k,const char*v){assert(!locked);properties[k]=v;}
};
struct Model {
 static constexpr uint64_t base=0x100000000,A=base+0x769000,B=base+0x49e000;
 std::vector<uint8_t>image,file;
 std::string name="sharingd",path="/usr/libexec/sharingd";
 uint8_t hash[20]={0xc5,0x6a,0xd2,0x74,0x53,0x9c,0xae,0x5a,0x0f,0x29,0x1e,0xaa,0x05,0xc1,0x5e,0x3c,0x93,0x92,0x53,0x1d};
 unsigned reads=0,writes=0,protects=0,mapQueries=0,gets=0,puts=0,pa=5,pb=5;
 bool noVnode=false,noHash=false,pathError=false,readFail=false,protectFail=false,persistentWriteFailure=false;
 Model():image(0x900000,0){
  uint32_t h[]={0xfeedfacf,0x01000007,3,2,134,0x3cc0,0,0};memcpy(image.data(),h,sizeof h);
  uint8_t u[]={0x1b,0,0,0,24,0,0,0,0x2d,0x79,0xdb,0xe0,0x3e,0x36,0x33,0x9e,0x8a,0xed,0,0xf9,0x56,0x67,0xb1,0x7d};memcpy(image.data()+0x1130,u,sizeof u);
  uint8_t a[]={0xe8,0x7d,0xf3,0x07,0},b[]={0xe8,0xf8,0x57,0x07,0},e[]={0x55,0x48,0x89,0xe5,0x41,0x57};
  memcpy(image.data()+0x41fbde,a,5);memcpy(image.data()+0x429763,b,5);memcpy(image.data()+0x49ef60,e,6);file=image;
 }
};
using vm_map_t=Model*;static Model*m=nullptr;
static void originalQoS(task_t,thread_t){assert(!locked);++originalCalls;}
static void*getBSD(task_t t){return t;}
static vm_map_t getMap(task_t){++m->mapQueries;return m;}
static vm_map_offset_t mapMin(vm_map_t){return Model::base;}
static kern_return_t readMap(vm_map_t,uint64_t at,const void*out,size_t n){++m->reads;assert(at>=Model::base&&at-Model::base+n<=m->image.size());if(m->readFail)return 17;memcpy(const_cast<void*>(out),m->image.data()+at-Model::base,n);return 0;}
static kern_return_t writeMap(vm_map_t,const void*in,uint64_t at,size_t n){++m->writes;assert((at>=Model::A?m->pa:m->pb)==3);assert(at>=Model::base&&at-Model::base+n<=m->image.size());memcpy(m->image.data()+at-Model::base,in,m->persistentWriteFailure?n/2:n);return m->persistentWriteFailure?17:0;}
static kern_return_t protectMap(vm_map_t,uint64_t at,size_t n,boolean_t max,vm_prot_t flags){assert(n==4096&&!max&&(flags==19||flags==5));++m->protects;if(m->protectFail)return 17;assert(at==Model::A||at==Model::B);(at==Model::A?m->pa:m->pb)=unsigned(flags)&7;return 0;}
static boolean_t checkMap(vm_map_t,uint64_t at,uint64_t end,vm_prot_t flags){assert(end==at+4096&&(at==Model::A||at==Model::B));unsigned p=at==Model::A?m->pa:m->pb;return (p&unsigned(flags))==unsigned(flags);}
static int procPID(proc_t){return 789;}
static void procName(int pid,char*out,int length){assert(pid==789);snprintf(out,size_t(length),"%s",m->name.c_str());}
static vnode_t getVnode(proc_t){++m->gets;return m->noVnode?nullptr:m;}
static int putVnode(vnode_t){++m->puts;return 0;}
static const uint8_t*getHash(proc_t){return m->noHash?nullptr:m->hash;}
static void signalProc(int pid,int sig){assert(pid==789&&sig==SIGKILL&&!locked);++signals;}
static int vn_getpath(vnode_t,char*out,int*n){assert(size_t(*n)>m->path.size());if(m->pathError)return 17;memcpy(out,m->path.c_str(),m->path.size()+1);return 0;}
struct KernelPatcher {
 static constexpr int KernelID=0;enum class Error{NoError,Missing};Error error=Error::NoError;
 void clearError(){error=Error::NoError;}Error getError(){return error;}
 mach_vm_address_t solveSymbol(int,const char*n){
  ++lookups;if(missingSymbol==n){error=Error::Missing;return 0;}
  if(!strcmp(n,"_osversion"))return reinterpret_cast<uintptr_t>(osBuild);
  const char*names[]={"_get_bsdtask_info","_get_task_map","_get_map_min","_vm_map_read_user","_vm_map_write_user","_mach_vm_protect","_vm_map_check_protection","_proc_pid","_proc_name","_proc_getexecutablevnode_noblock","_vnode_put","_cs_get_cdhash","_proc_signal"};
  uintptr_t functions[]={reinterpret_cast<uintptr_t>(&getBSD),reinterpret_cast<uintptr_t>(&getMap),reinterpret_cast<uintptr_t>(&mapMin),reinterpret_cast<uintptr_t>(&readMap),reinterpret_cast<uintptr_t>(&writeMap),reinterpret_cast<uintptr_t>(&protectMap),reinterpret_cast<uintptr_t>(&checkMap),reinterpret_cast<uintptr_t>(&procPID),reinterpret_cast<uintptr_t>(&procName),reinterpret_cast<uintptr_t>(&getVnode),reinterpret_cast<uintptr_t>(&putVnode),reinterpret_cast<uintptr_t>(&getHash),reinterpret_cast<uintptr_t>(&signalProc)};
  for(unsigned i=0;i<13;++i)if(!strcmp(n,names[i]))return functions[i];assert(false);return 0;
 }
 struct RouteRequest{template<class Fn>RouteRequest(const char*n,Fn,mach_vm_address_t&orig){assert(!strcmp(n,"_task_set_main_thread_qos"));orig=reinterpret_cast<uintptr_t>(&originalQoS);}};
 bool routeMultipleLong(int,RouteRequest*,int n){assert(n==1);++routes;return !routeFail;}
};
#define FunctionCast(fn,original) reinterpret_cast<decltype(&fn)>(original)
