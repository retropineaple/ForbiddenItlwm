#include <AWDLOnDemand.hpp>
#include <cassert>

int main() {
    ItlAWDL::OnDemand d;
    const uint64_t hold = ItlAWDL::OnDemand::kHoldUS;
    uint64_t now = 40000000;
    // The first look starts the hold even with AWDL off; then the listener goes and stays away.
    assert(d.wanted(false, now));
    assert(d.wanted(false, now + hold - 1));
    assert(!d.wanted(false, now + hold));
    assert(!d.wanted(false, now + 100 * hold));
    // macOS turns AWDL on: wanted at once, for as long as it's on.
    now += 100 * hold;
    assert(d.wanted(true, now));
    now += 10 * hold;
    assert(d.wanted(true, now));
    // A short off/on keeps it; a long off removes it.
    assert(d.wanted(false, now + hold / 2));
    assert(d.wanted(true, now + hold / 2));
    assert(d.wanted(false, now + hold));
    assert(!d.wanted(false, now + hold / 2 + hold));
    return 0;
}
