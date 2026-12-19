// SPDX-License-Identifier: GPL-2.0-or-later
#include "IwmAWDLBeacon.hpp"
#include <cassert>
#include <cstdio>
#include <cstring>

using namespace ItlIwmAWDL;

static size_t beacon(uint8_t (&frame)[128], const uint8_t *ssid, uint8_t length)
{
    memset(frame, 0, sizeof(frame));
    frame[0] = 0x80;
    // A well-formed unrelated information element preceding the SSID.
    frame[36] = 1;
    frame[37] = 1;
    frame[38] = 0x82;
    frame[39] = 0;
    frame[40] = length;
    memcpy(frame + 41, ssid, length);
    return 41 + length;
}

int main()
{
    constexpr uint64_t expected = 0x85944171f73967e8ULL;
    static_assert(beaconFingerprint("85944171f73967e8") == expected, "lowercase hex");
    static_assert(beaconFingerprint("85944171F73967E8") == expected, "uppercase hex");
    static_assert(beaconFingerprint("0000000000000001") == 1, "leading zeros");
    static_assert(beaconFingerprint("0000000000000000") == 0, "disabled");
    static_assert(beaconFingerprint("85944171f73967e") == 0, "short");
    static_assert(beaconFingerprint("85944171f73967e80") == 0, "long");
    static_assert(beaconFingerprint("85944171f73967eg") == 0, "invalid hex");
    static_assert(beaconFingerprint("0x5944171f73967e") == 0, "no prefix");
    static_assert(beaconFingerprint(" 5944171f73967e8") == 0, "no whitespace");
    static_assert(beaconFingerprint(nullptr) == 0, "missing");

    uint8_t frame[128];
    const uint8_t ssid[] = {'f', 'o', 'o', 'b', 'a', 'r'};
    size_t length = beacon(frame, ssid, sizeof(ssid));
    assert(matchingBeacon(frame, length, expected));
    assert(!matchingBeacon(frame, length, expected ^ 1));
    assert(!matchingBeacon(frame, length, 0));
    assert(!matchingBeacon(nullptr, length, expected));
    for (size_t prefix = 0; prefix < length; ++prefix)
        assert(!matchingBeacon(frame, prefix, expected));

    frame[0] = 0x50; // Probe response has the same fixed fields.
    assert(!matchingBeacon(frame, length, expected));
    frame[0] = 0x80;
    frame[1] = 0x80; // An ordered management header is outside this parser.
    assert(!matchingBeacon(frame, length, expected));
    frame[1] = 0;
    frame[22] = 1; // Nonzero fragment number.
    assert(!matchingBeacon(frame, length, expected));
    frame[22] = 0;

    frame[length] = 3;
    assert(!matchingBeacon(frame, length + 1, expected));
    frame[length + 1] = 1;
    assert(!matchingBeacon(frame, length + 2, expected));
    frame[length + 2] = 6;
    assert(matchingBeacon(frame, length + 3, expected));
    frame[length] = 0; // Duplicate SSID.
    assert(!matchingBeacon(frame, length + 3, expected));

    const uint8_t hidden[sizeof(ssid)] = {};
    length = beacon(frame, hidden, sizeof(hidden));
    assert(!matchingBeacon(frame, length, 0xd7e4fcfa299d713dULL));
    length = beacon(frame, hidden, 0);
    assert(!matchingBeacon(frame, length, 0xcbf29ce484222325ULL));

    uint8_t longest[33];
    memset(longest, 'A', sizeof(longest));
    length = beacon(frame, longest, 32);
    assert(matchingBeacon(frame, length, 0x306ab9010d326445ULL));
    length = beacon(frame, longest, 33);
    assert(!matchingBeacon(frame, length, 0x77bc60c96c9ff2ccULL));

    const uint8_t utf8[] = {'C', 'a', 'f', 0xc3, 0xa9};
    length = beacon(frame, utf8, sizeof(utf8));
    assert(matchingBeacon(frame, length, 0x061be9a13f8f0129ULL));
    const uint8_t embeddedZero[] = {'x', 0, 'y'};
    length = beacon(frame, embeddedZero, sizeof(embeddedZero));
    assert(matchingBeacon(frame, length, 0xbe5fb1197ece6914ULL));

    std::puts("iwm beacon fingerprint and bounded information element parsing passed");
}
