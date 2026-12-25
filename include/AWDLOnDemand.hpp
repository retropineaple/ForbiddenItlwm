#ifndef AWDL_ON_DEMAND_HPP
#define AWDL_ON_DEMAND_HPP

#include <stdint.h>

namespace ItlAWDL {

// -itlawdlondemand: whether the listener should exist. It follows macOS's own AWDL on/off, and stays a little after
// the last "on", so a short off/on (or the first seconds after startup, while the country is learned) doesn't
// remove and add it again.
struct OnDemand {
    static constexpr uint64_t kHoldUS = 5000000ULL;
    uint64_t lastOnUS = 0;
    bool wanted(bool macOSOn, uint64_t nowUS) {
        if (macOSOn || !lastOnUS)
            lastOnUS = nowUS;
        return nowUS - lastOnUS < kHoldUS;
    }
};

} // namespace ItlAWDL

#endif
