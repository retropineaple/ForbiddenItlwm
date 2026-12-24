// Counting the channel a macOS AWDL plan names most in its AWDL slots.
#pragma once
#include <stdint.h>

namespace ItlAWDL {

struct PlanMajority {
    uint8_t channel;
    unsigned count;
    unsigned slots;
};

// Slots 6, 7, 14 and 15 are the phone's Wi-Fi slots, not AWDL. `minChannel` and
// `maxChannel` restrict the candidates to one band.
inline PlanMajority planMajority(const uint8_t plan[16], unsigned minChannel, unsigned maxChannel)
{
    PlanMajority result = { 0, 0, 0 };
    if (!plan || minChannel > maxChannel)
        return result;
    for (unsigned n = 0; n < 16; ++n) {
        if ((n & 7) >= 6)
            continue;
        ++result.slots;
        const unsigned channel = plan[n];
        if (channel < minChannel || channel > maxChannel)
            continue;
        unsigned count = 0;
        for (unsigned m = 0; m < 16; ++m)
            count += (m & 7) < 6 && plan[m] == channel;
        if (count > result.count) {
            result.count = count;
            result.channel = uint8_t(channel);
        }
    }
    return result;
}

} // namespace ItlAWDL
