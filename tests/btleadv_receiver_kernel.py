"""Exercise the actual receiver-only route/startup glue with owned VM mocks."""
from pathlib import Path
import subprocess,tempfile
root=Path(__file__).resolve().parents[1]
s=(root/'BTLEAdvFixup/kern_start.cpp').read_text();a=s.index('// Receiver compatibility is a separate opt-in path.');b=s.index('// APFS\'s check of file data',a);code=s[a:b]
prefix=(root/'tests/fixtures/receiver_identity_kernel.cpp').read_text()
main=r'''
static void reset(Model&model){
 assert(!locked&&!scratchLive);if(receiverInstallLock)IOLockFree(receiverInstallLock);
 receiverInstallLock=nullptr;receiverPublishCall=nullptr;receiverRequested=receiverHookReady=receiverHalted=false;receiverCounters={};origReceiverQos=reinterpret_cast<uintptr_t>(&originalQoS);receiverOSBuild=nullptr;
 asked=lockFail=workerFail=scratchFail=routeFail=false;lockAlloc=workers=lookups=routes=scratchAlloc=originalCalls=published=signals=0;missingSymbol.clear();strcpy(osBuild,"25G342");IORegistryEntry::getRegistryRoot()->properties.clear();m=&model;
}
static void route(){initializeReceiverIdentity();KernelPatcher p;routeReceiverIdentity(p);}
static std::string status(){if(receiverInstallLock&&receiverPublishCall)publishReceiverIdentity(nullptr,nullptr);return IORegistryEntry::getRegistryRoot()->properties["BTLEAdvReceiverIdentity"];}
static void unchanged(const std::vector<uint8_t>&before){assert(m->image==before&&!m->writes&&!m->protects&&!scratchAlloc&&!signals);}
int main(){
 Model off;reset(off);route();assert(!lockAlloc&&!workers&&!lookups&&!routes&&IORegistryEntry::getRegistryRoot()->properties.empty());patchedReceiverQos(&off,nullptr);assert(originalCalls==1&&!off.mapQueries&&!off.reads);
#if defined(BTLEADV_SEQUOIA) || defined(BTLEADV_SONOMA)
 asked=true;route();assert(!lookups&&!routes&&!receiverHookReady);assert(status().find("unsupported_platform")!=std::string::npos);IOLockFree(receiverInstallLock);receiverInstallLock=nullptr;
 puts("Actual receiver route: unsupported platform published, zero symbol lookups/hooks/writes");return 0;
#else
 for(unsigned failure=0;failure<2;++failure){Model x;reset(x);asked=true;lockFail=failure==0;workerFail=failure==1;route();assert(!receiverInstallLock&&!lookups&&!routes);assert(status().find("resources_unavailable")!=std::string::npos);}
 for(unsigned test=0;test<4;++test){Model x;reset(x);asked=true;
  if(test==0)strcpy(osBuild,"25G343");if(test==1)missingSymbol="_osversion";if(test==2)missingSymbol="_vm_map_write_user";if(test==3)routeFail=true;
  route();assert(!receiverHookReady&&!x.reads&&!x.writes&&!x.protects);auto text=status();assert(text.find("enabled=0")!=std::string::npos);assert(text.find(test==0?"unsupported_os_build":test==3?"startup_hook_failed":"missing_")!=std::string::npos);
  if(test==0)assert(lookups==1&&!routes);
 }
 for(unsigned test=0;test<12;++test){Model x;reset(x);asked=true;route();assert(receiverHookReady);
  if(test==0)x.name="other";if(test==1)x.path="/tmp/sharingd";if(test==2)x.hash[0]^=1;if(test==3)x.noHash=true;if(test==4)x.noVnode=true;if(test==5)x.pathError=true;
  if(test==6)x.image[0]^=1;if(test==7)x.image[0x1138]^=1;if(test==8)x.image[0x41fbde]^=1;if(test==9)x.image[0x429763]^=1;if(test==10)x.readFail=true;if(test==11)strcpy(osBuild,"25G343");
  auto before=x.image;patchedReceiverQos(&x,nullptr);unchanged(before);assert(originalCalls==1);
  assert(x.puts==(x.gets&&!x.noVnode?1U:0U));if(test<6||test==11)assert(!x.mapQueries&&!x.reads);
  auto text=status();assert(text.find("enabled=0")!=std::string::npos&&text.find("privateWrites=0")!=std::string::npos);
 }
 // Real boot ordering: kern.osversion is empty at the early patcher callback.
 // No map access while unset or after it resolves to an unsupported build.
 for(unsigned supported=0;supported<2;++supported){Model x;reset(x);asked=true;osBuild[0]=0;route();assert(receiverHookReady&&status().find("awaiting_os_build")!=std::string::npos);auto before=x.image;patchedReceiverQos(&x,nullptr);unchanged(before);assert(!x.mapQueries&&!x.reads&&status().find("unsupported_os_build")!=std::string::npos);strcpy(osBuild,supported?"25G342":"25G343");patchedReceiverQos(&x,nullptr);if(supported)assert(receiverCounters.installed==1&&receiverCounters.active&&x.writes==2);else{unchanged(before);assert(!x.mapQueries&&!x.reads);}}
 Model good;reset(good);asked=true;route();auto original=good.file;patchedReceiverQos(&good,nullptr);assert(receiverCounters.installed==1&&receiverCounters.active&&good.writes==2&&good.pa==5&&good.pb==5&&good.file==original);auto after=good.image;unsigned writes=good.writes;patchedReceiverQos(&good,nullptr);assert(receiverCounters.already==1&&good.writes==writes&&good.image==after&&good.puts==2);assert(status().find("already_installed")!=std::string::npos);
 Model allocation;reset(allocation);asked=true;route();scratchFail=true;patchedReceiverQos(&allocation,nullptr);assert(!allocation.writes&&!allocation.protects&&!scratchLive&&status().find("scratch_unavailable")!=std::string::npos);
 Model refused;reset(refused);asked=true;route();refused.protectFail=true;patchedReceiverQos(&refused,nullptr);assert(!refused.writes&&!signals&&!receiverCounters.active&&status().find("private_protection_refused")!=std::string::npos);
 Model fatal;reset(fatal);asked=true;route();fatal.persistentWriteFailure=true;patchedReceiverQos(&fatal,nullptr);assert(receiverHalted&&!receiverCounters.active&&signals==1&&status().find("rollback_failed_halted")!=std::string::npos);unsigned reads=fatal.reads;patchedReceiverQos(&fatal,nullptr);assert(fatal.reads==reads&&signals==1);
 IOLockFree(receiverInstallLock);receiverInstallLock=nullptr;assert(!scratchLive);
 puts("Actual receiver kernel glue: flag-off zero resources/lookups/hooks, unknown OS/path/CDHash/UUID/calls zero writes/protection, vnode puts, native COW success/idempotence, allocation/protection refusal and fatal halt passed");
#endif
}
'''
with tempfile.TemporaryDirectory(prefix='receiver-kernel-') as d:
 p=Path(d);(p/'test.cpp').write_text(prefix+code+main)
 for name,defines in [('tahoe',[]),('sequoia',['-DBTLEADV_SEQUOIA']),('sonoma',['-DBTLEADV_SONOMA'])]:
  subprocess.run(['xcrun','clang++','-std=c++17','-fsanitize=address,undefined',*defines,'-I',str(root/'BTLEAdvFixup'),str(p/'test.cpp'),'-o',str(p/name)],check=True);subprocess.run([str(p/name)],check=True)
