// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace ItlIwmAWDL {

// Boot argument syntax is exactly 16 hex digits. Zero denotes a disabled
// match. The caller supplies a NUL-terminated string.
constexpr uint64_t beaconFingerprint(const char *value)
{
    if (!value)
        return 0;
    uint64_t result = 0;
    for (size_t i = 0; i < 16; ++i) {
        const char c = value[i];
        unsigned digit = 0;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else
            return 0;
        result = (result << 4) | digit;
    }
    return value[16] == '\0' ? result : 0;
}

// The caller has checked the RX status and supplies a contiguous MPDU without
// radiotap or FCS. Match only a complete, unfragmented beacon with one visible
// SSID. The fingerprint selects every AP that advertises the same name.
inline bool matchingBeacon(const uint8_t *frame, size_t length, uint64_t fingerprint)
{
    constexpr size_t fixedLength = 24 + 12;
    constexpr size_t maxSsidLength = 32;
    if (!frame || !fingerprint || length < fixedLength || frame[0] != 0x80 ||
        (frame[1] & 0xc7) || (frame[22] & 0x0f))
        return false;

    const uint8_t *ssid = nullptr;
    size_t ssidLength = 0;
    for (size_t offset = fixedLength; offset < length;) {
        if (length - offset < 2)
            return false;
        const uint8_t tag = frame[offset++];
        const size_t count = frame[offset++];
        if (count > length - offset)
            return false;
        if (tag == 0) {
            if (ssid || !count || count > maxSsidLength)
                return false;
            ssid = frame + offset;
            ssidLength = count;
        }
        offset += count;
    }
    if (!ssid)
        return false;

    uint64_t hash = 0xcbf29ce484222325ULL;
    uint8_t nonzero = 0;
    for (size_t i = 0; i < ssidLength; ++i) {
        nonzero |= ssid[i];
        hash = (hash ^ ssid[i]) * 0x100000001b3ULL;
    }
    return nonzero && hash == fingerprint;
}

} // namespace ItlIwmAWDL
