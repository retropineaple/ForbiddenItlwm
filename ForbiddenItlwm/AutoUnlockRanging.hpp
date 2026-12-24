//
//  AutoUnlockRanging.hpp
//  Opt-in experimental Auto Unlock hybrid ranging (issue #85).
//
//  Enabled explicitly by the -itlawdlfakeranging boot argument on verified
//  builds. Performs the protected category-9 Watch exchange, authenticates
//  responses with CCMP-128 and gates completion on the Watch's hardware RX
//  RSSI (default -68 dBm, configurable via itlrange_min_rssi=<dBm>;
//  itlrange_min_rssi=-120 is an explicit unsafe gate-disable choice). Timing
//  remains synthetic; this is not equivalent to native secure ToF ranging.
//  Key-reuse/fingerprint history is per boot only; there is no persistent
//  replay store or platform attestation.
//

#ifndef AutoUnlockRanging_hpp
#define AutoUnlockRanging_hpp

#include <IOKit/IOService.h>
#include <stdint.h>

namespace AutoUnlockRanging {

constexpr unsigned kCapsMask = 132;

void init(IOService *owner);
void stop(IOService *owner);
void cleanup(IOService *owner);
bool enabled();
void noteAssistedDiscovery(bool active);

IOReturn handleEnable(IOService *controller, const void *data);
IOReturn handleStart(IOService *controller, const void *data);
IOReturn handleAuthenticate(IOService *controller, const void *data);

} // namespace AutoUnlockRanging

#endif /* AutoUnlockRanging_hpp */
