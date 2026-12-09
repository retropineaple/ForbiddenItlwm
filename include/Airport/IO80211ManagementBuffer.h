// Selects the native declarations for the macOS version this kext is built for.
#pragma once
#if defined(__MAC_13_0) && __IO80211_TARGET == __MAC_13_0
// Ventura 13.7.8 (22H730): as on Sonoma, the virtual interface owns the pool and IO80211Buffer's helpers are
// plain exports; IO80211BufferPool::getBuffer is in the same slot (0x118), and every import below exists there.
#include "macOS14/IO80211ManagementBuffer.h"
#elif __IO80211_TARGET == __MAC_14_4
#include "macOS14/IO80211ManagementBuffer.h"   // Sonoma 14.8.9 (23J631)
#elif __IO80211_TARGET == __MAC_15_2
#include "macOS15/IO80211ManagementBuffer.h"
#else
#include "macOS26/IO80211ManagementBuffer.h"
#endif
