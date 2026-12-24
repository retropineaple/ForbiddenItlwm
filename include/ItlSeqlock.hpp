// Small seqlock helpers for the atomic single-writer snapshots shared with the
// RX task and the gated workloop.
#pragma once
#include <stdint.h>
#include <string.h>

namespace ItlSeqlock {

template <typename T, typename Writer>
inline void write(volatile uint32_t &seq, T &value, Writer writer)
{
    uint32_t s = __atomic_load_n(&seq, __ATOMIC_RELAXED);
    if (s & 1U)
        ++s;
    __atomic_store_n(&seq, s + 1U, __ATOMIC_RELEASE);
    writer(value);
    __atomic_store_n(&seq, s + 2U, __ATOMIC_RELEASE);
}

template <typename T>
inline bool read(volatile uint32_t &seq, const T &value, T *out, unsigned tries = 8)
{
    if (!out)
        return false;
    for (unsigned n = 0; n < tries; ++n) {
        const uint32_t s1 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
        if (s1 & 1U)
            continue;
        memcpy(out, &value, sizeof(T));
        const uint32_t s2 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
        if (s1 == s2)
            return true;
    }
    return false;
}

} // namespace ItlSeqlock
