// Ventura 13.7.8 (22H730) support switches.
// Ventura's IO80211Family has no Protocol layer (IO80211InfraProtocol, IO80211AWDLProtocol): the station interface
// sits on IO80211InfraInterface and the AWDL interface on IO80211VirtualInterface, as Apple's own Ventura Broadcom
// driver does. Station ioctls reach the controller through apple80211SkywalkRequest instead of one virtual method
// each, and a few controller and AWDL methods have older names or signatures. A method marked
// ITL_PROTOCOL_OVERRIDE overrides a native method on Sonoma and later; on Ventura it is an ordinary method that the
// Ventura dispatch calls. tools/abi/audit_ventura.py checks every native slot of the three driver classes.
#pragma once
#include <Availability.h>
#if !defined(AIRPORT_WCL) && defined(__MAC_13_0) && __IO80211_TARGET == __MAC_13_0
#define ITL_VENTURA 1
#define ITL_PROTOCOL_OVERRIDE
#else
#define ITL_PROTOCOL_OVERRIDE override
#endif
