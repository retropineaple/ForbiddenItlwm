#pragma once
// Per-peer unicast AWDL data activity tracker for hal_iwm.
//
// Feeds AirportItlwmV2's -itlpeercache path (ItlAWDLInterface::runPeerCache)
// with recent unicast RX/TX timestamps so IO80211AWDLPeerManager keeps the
// active peer cached and stays in Data mode instead of evicting the peer for
// inactivity and dropping into Low Power mode mid-transfer.
#include <AWDLPeerCache.hpp>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace ItlAWDL {

struct IwmDataActivity {
    static constexpr unsigned kSlots = 8;

    struct Slot {
        uint8_t addr[6];
        uint64_t rxUS;
        uint64_t txUS;
    };

    Slot slots[kSlots]{};
    mutable uint32_t seq = 0;
    uint32_t writerLock = 0;

    static bool validUnicast(const uint8_t *addr) {
        if (!addr || (addr[0] & 1U))
            return false;
        return (addr[0] | addr[1] | addr[2] | addr[3] | addr[4] | addr[5]) != 0;
    }

    bool tryAcquireWriter() {
        for (unsigned i = 0; i < 32; ++i) {
            if (__atomic_exchange_n(&writerLock, 1U, __ATOMIC_ACQUIRE) == 0U)
                return true;
        }
        return false;
    }

    void releaseWriter() {
        __atomic_store_n(&writerLock, 0U, __ATOMIC_RELEASE);
    }

    void note(const uint8_t *addr, uint64_t nowUS, bool isRx) {
        if (!validUnicast(addr) || !nowUS)
            return;
        if (!tryAcquireWriter())
            return;

        const uint32_t s = __atomic_load_n(&seq, __ATOMIC_RELAXED);
        __atomic_store_n(&seq, s + 1U, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);

        Slot *target = nullptr;
        Slot *empty = nullptr;
        Slot *oldest = &slots[0];
        uint64_t oldestTS = UINT64_MAX;
        for (unsigned i = 0; i < kSlots; ++i) {
            Slot &slot = slots[i];
            const uint64_t last = slot.rxUS > slot.txUS ? slot.rxUS : slot.txUS;
            if (!last) {
                if (!empty)
                    empty = &slot;
                continue;
            }
            if (memcmp(slot.addr, addr, 6) == 0) {
                target = &slot;
                break;
            }
            if (last < oldestTS) {
                oldestTS = last;
                oldest = &slot;
            }
        }

        if (target) {
            if (isRx) {
                if (nowUS > target->rxUS)
                    target->rxUS = nowUS;
            } else {
                if (nowUS > target->txUS)
                    target->txUS = nowUS;
            }
        } else {
            Slot *dst = empty ? empty : oldest;
            memcpy(dst->addr, addr, 6);
            dst->rxUS = isRx ? nowUS : 0;
            dst->txUS = isRx ? 0 : nowUS;
        }

        __atomic_store_n(&seq, s + 2U, __ATOMIC_RELEASE);
        releaseWriter();
    }

    void noteRx(const uint8_t *peerAddr, uint64_t nowUS) {
        note(peerAddr, nowUS, true);
    }

    void noteTx(const uint8_t *peerAddr, uint64_t nowUS) {
        note(peerAddr, nowUS, false);
    }

    bool hasRecentRx(const uint8_t *peerAddr, uint64_t nowUS, uint64_t withinUS) const {
        if (!validUnicast(peerAddr) || !nowUS)
            return false;
        Slot copy[kSlots]{};
        bool consistent = false;
        for (unsigned attempt = 0; attempt < 8; ++attempt) {
            const uint32_t s1 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
            if (s1 & 1U)
                continue;
            memcpy(copy, slots, sizeof(copy));
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            const uint32_t s2 = __atomic_load_n(&seq, __ATOMIC_RELAXED);
            if (s1 == s2) {
                consistent = true;
                break;
            }
        }
        if (!consistent)
            return false;
        for (unsigned i = 0; i < kSlots; ++i) {
            const Slot &c = copy[i];
            if (c.rxUS && c.rxUS <= nowUS && nowUS - c.rxUS < withinUS &&
                memcmp(c.addr, peerAddr, 6) == 0)
                return true;
        }
        return false;
    }

    void clear() {
        if (!tryAcquireWriter())
            return;
        const uint32_t s = __atomic_load_n(&seq, __ATOMIC_RELAXED);
        __atomic_store_n(&seq, s + 1U, __ATOMIC_RELAXED);
        __atomic_thread_fence(__ATOMIC_RELEASE);
        memset(slots, 0, sizeof(slots));
        __atomic_store_n(&seq, s + 2U, __ATOMIC_RELEASE);
        releaseWriter();
    }

    unsigned snapshot(DataPeer *out, unsigned max, uint64_t nowUS, uint64_t withinUS) const {
        if (!out || !max || !nowUS)
            return 0;
        Slot copy[kSlots]{};
        bool consistent = false;
        for (unsigned attempt = 0; attempt < 8; ++attempt) {
            const uint32_t s1 = __atomic_load_n(&seq, __ATOMIC_ACQUIRE);
            if (s1 & 1U)
                continue;
            memcpy(copy, slots, sizeof(copy));
            __atomic_thread_fence(__ATOMIC_ACQUIRE);
            const uint32_t s2 = __atomic_load_n(&seq, __ATOMIC_RELAXED);
            if (s1 == s2) {
                consistent = true;
                break;
            }
        }
        if (!consistent)
            return 0;
        unsigned n = 0;
        for (unsigned i = 0; i < kSlots && n < max; ++i) {
            const Slot &c = copy[i];
            if (!recentData(c.rxUS, c.txUS, nowUS, withinUS))
                continue;
            const uint64_t rx = c.rxUS <= nowUS ? c.rxUS : 0;
            const uint64_t tx = c.txUS <= nowUS ? c.txUS : 0;
            n = addDataPeer(out, n, max, c.addr, rx, tx);
        }
        return n;
    }
};

} // namespace ItlAWDL
