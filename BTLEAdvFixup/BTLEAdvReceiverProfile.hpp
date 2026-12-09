// SPDX-License-Identifier: GPL-3.0-only
// Exact software identity gate. Unknown images never reach a protection/write call.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace BTLEAdv {
enum class ReceiverProfileResult:uint32_t {
    Disabled, UnsupportedPlatform, UnsupportedOSBuild, WrongPath, UnsupportedSignature,
    InvalidRange, HeaderRead, UnsupportedHeader, UUIDRead, UnsupportedUUID,
    CallerRead, UnsupportedCallers, Ready
};
inline const char *receiverProfileStatus(ReceiverProfileResult r) {
    switch(r) {
        case ReceiverProfileResult::Disabled:return "disabled";
        case ReceiverProfileResult::UnsupportedPlatform:return "unsupported_platform";
        case ReceiverProfileResult::UnsupportedOSBuild:return "unsupported_os_build";
        case ReceiverProfileResult::WrongPath:return "wrong_executable_path";
        case ReceiverProfileResult::UnsupportedSignature:return "unsupported_cdhash";
        case ReceiverProfileResult::InvalidRange:return "invalid_map_range";
        case ReceiverProfileResult::HeaderRead:return "header_read_failed";
        case ReceiverProfileResult::UnsupportedHeader:return "unsupported_macho_header";
        case ReceiverProfileResult::UUIDRead:return "uuid_read_failed";
        case ReceiverProfileResult::UnsupportedUUID:return "unsupported_sharingd_uuid";
        case ReceiverProfileResult::CallerRead:return "caller_read_failed";
        case ReceiverProfileResult::UnsupportedCallers:return "unsupported_call_sites";
        case ReceiverProfileResult::Ready:return "profile_ready";
    }
    return "unknown_profile_result";
}
inline bool receiverOSBuildKnown(const char *build) { return build && !strcmp(build,"25G342"); }
// The hash is the signed executable's public CodeDirectory identity, not a
// device/account identifier. Path, OS build, Mach-O UUID and call sites also gate.
inline ReceiverProfileResult receiverIdentityAllowed(bool requested,bool platform,const char*build,
                                                     const char*path,const uint8_t*cdhash,size_t length) {
    if(!requested)return ReceiverProfileResult::Disabled;
    if(!platform)return ReceiverProfileResult::UnsupportedPlatform;
    if(!receiverOSBuildKnown(build))return ReceiverProfileResult::UnsupportedOSBuild;
    if(!path||strcmp(path,"/usr/libexec/sharingd"))return ReceiverProfileResult::WrongPath;
    static constexpr uint8_t expected[]={0xc5,0x6a,0xd2,0x74,0x53,0x9c,0xae,0x5a,0x0f,0x29,0x1e,0xaa,0x05,0xc1,0x5e,0x3c,0x93,0x92,0x53,0x1d};
    if(!cdhash||length!=sizeof(expected)||memcmp(cdhash,expected,sizeof(expected)))return ReceiverProfileResult::UnsupportedSignature;
    return ReceiverProfileResult::Ready;
}
template<class Read>
ReceiverProfileResult inspectReceiverImage(uint64_t base,Read read) {
    if(!base||(base&4095)||base>UINT64_MAX-0x76e000)return ReceiverProfileResult::InvalidRange;
    uint32_t header[8]{};
    if(read(base,header,sizeof(header)))return ReceiverProfileResult::HeaderRead;
    if(header[0]!=0xfeedfacf||header[1]!=0x01000007||header[3]!=2||header[4]!=134||header[5]!=0x3cc0)
        return ReceiverProfileResult::UnsupportedHeader;
    static constexpr uint8_t uuid[]={0x1b,0,0,0,24,0,0,0,0x2d,0x79,0xdb,0xe0,0x3e,0x36,0x33,0x9e,0x8a,0xed,0,0xf9,0x56,0x67,0xb1,0x7d};
    uint8_t actual[sizeof(uuid)]{};
    if(read(base+0x1130,actual,sizeof(actual)))return ReceiverProfileResult::UUIDRead;
    if(memcmp(actual,uuid,sizeof(actual)))return ReceiverProfileResult::UnsupportedUUID;
    static constexpr uint8_t outer[]={0xe8,0x7d,0xf3,0x07,0x00},eligible[]={0xe8,0xf8,0x57,0x07,0x00};
    uint8_t caller[5]{};
    if(read(base+0x41fbde,caller,sizeof(caller)))return ReceiverProfileResult::CallerRead;
    if(memcmp(caller,outer,sizeof(caller)))return ReceiverProfileResult::UnsupportedCallers;
    if(read(base+0x429763,caller,sizeof(caller)))return ReceiverProfileResult::CallerRead;
    if(memcmp(caller,eligible,sizeof(caller)))return ReceiverProfileResult::UnsupportedCallers;
    return ReceiverProfileResult::Ready;
}
}
