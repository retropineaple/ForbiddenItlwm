#pragma once
// Host-side RX A-MPDU reorder buffer for iwm AWDL RX Block Ack (-itlawdlrxba).
//
// Intel 9000-series MQ RX hardware de-aggregates incoming A-MPDUs and tags each
// MPDU's descriptor with (baid, sn, nssn, old_sn), leaving sequence reordering
// to the host. Without this buffer, any MPDU retransmission inside an A-MPDU
// hands trailing MPDUs to awdl0 out of order, collapsing TCP/QUIC throughput.
#include <stddef.h>
#include <stdint.h>

namespace ItlAWDL {

constexpr uint16_t kIwmRxReorderMaxWindow = 64;
constexpr uint16_t kIwmRxReorderSnMask = 0x0fff;
constexpr uint64_t kIwmRxReorderTimeoutUS = 50000ULL;

inline bool rxSnLess(uint16_t a, uint16_t b) {
    return static_cast<int16_t>(((a - b) & kIwmRxReorderSnMask) << 4) < 0;
}

inline uint16_t rxSnDist(uint16_t from, uint16_t to) {
    return static_cast<uint16_t>((to - from) & kIwmRxReorderSnMask);
}

// True iff sn2 - bufSize < sn1 < sn2 in 12-bit modular arithmetic (same sense
// as hal_iwm's iwm_is_sn_less).
inline bool rxSnLessInWindow(uint16_t sn1, uint16_t sn2, uint16_t bufSize) {
    const uint16_t lo = static_cast<uint16_t>((sn2 - bufSize) & kIwmRxReorderSnMask);
    return rxSnLess(sn1, sn2) && !rxSnLess(sn1, lo);
}

struct RxReorderStats {
    uint32_t deliveredDirect = 0;
    uint32_t buffered = 0;
    uint32_t released = 0;
    uint32_t dupDropped = 0;
    uint32_t timeouts = 0;
    uint32_t barReleases = 0;
    uint32_t winJumps = 0;
};

template <typename FrameT>
struct RxReorderBuffer {
    struct Slot {
        FrameT frame = FrameT();
        size_t length = 0;
        uint64_t storedAtUS = 0;
    };

    bool active = false;
    bool valid = false;
    uint8_t baid = 0xff;
    uint8_t tid = 0;
    uint16_t headSn = 0;
    uint16_t bufSize = 0;
    uint16_t numStored = 0;
    Slot slots[kIwmRxReorderMaxWindow]{};
    RxReorderStats stats{};

    template <typename FreeFn>
    void reset(FreeFn &&freeFn) {
        for (uint16_t i = 0; i < kIwmRxReorderMaxWindow; ++i) {
            if (slots[i].frame) {
                freeFn(slots[i].frame);
                slots[i].frame = FrameT();
                slots[i].length = 0;
                slots[i].storedAtUS = 0;
            }
        }
        active = false;
        valid = false;
        baid = 0xff;
        tid = 0;
        headSn = 0;
        bufSize = 0;
        numStored = 0;
    }

    template <typename FreeFn>
    void start(uint8_t newBaid, uint8_t newTid, uint16_t ssn, uint16_t window, FreeFn &&freeFn) {
        reset(freeFn);
        if (!window || window > kIwmRxReorderMaxWindow)
            window = kIwmRxReorderMaxWindow;
        active = true;
        valid = false;
        baid = newBaid;
        tid = newTid;
        headSn = static_cast<uint16_t>(ssn & kIwmRxReorderSnMask);
        bufSize = window;
        numStored = 0;
    }

    bool matches(uint8_t frameBaid, uint8_t frameTid) const {
        return active && bufSize > 0 && frameBaid == baid && frameTid == tid;
    }

    template <typename DeliverFn>
    void drainContiguous(DeliverFn &&deliverFn) {
        if (!active || !bufSize)
            return;
        while (numStored > 0) {
            const uint16_t idx = static_cast<uint16_t>(headSn % bufSize);
            if (!slots[idx].frame)
                break;
            FrameT frame = slots[idx].frame;
            const size_t len = slots[idx].length;
            slots[idx].frame = FrameT();
            slots[idx].length = 0;
            slots[idx].storedAtUS = 0;
            --numStored;
            ++stats.released;
            headSn = static_cast<uint16_t>((headSn + 1) & kIwmRxReorderSnMask);
            deliverFn(frame, len);
        }
    }

    // Release all buffered frames up to `nssn` and advance `headSn = nssn`.
    // Handles jumps larger than `bufSize` by draining the entire window first
    // so no stored frame can ever be orphaned or overwritten.
    template <typename DeliverFn>
    void releaseTo(uint16_t nssn, DeliverFn &&deliverFn) {
        if (!active || !bufSize)
            return;
        nssn = static_cast<uint16_t>(nssn & kIwmRxReorderSnMask);
        const uint16_t dist = rxSnDist(headSn, nssn);
        if (dist == 0)
            return;
        // Ignore stale NSSN that sits behind headSn (possible after a timeout).
        if (dist > static_cast<uint16_t>(4096 - bufSize))
            return;
        const uint16_t steps = dist < bufSize ? dist : bufSize;
        for (uint16_t i = 0; i < steps; ++i) {
            const uint16_t idx = static_cast<uint16_t>(((headSn + i) & kIwmRxReorderSnMask) % bufSize);
            if (slots[idx].frame) {
                FrameT frame = slots[idx].frame;
                const size_t len = slots[idx].length;
                slots[idx].frame = FrameT();
                slots[idx].length = 0;
                slots[idx].storedAtUS = 0;
                --numStored;
                ++stats.released;
                deliverFn(frame, len);
            }
        }
        headSn = nssn;
    }

    template <typename DeliverFn>
    void flushAll(DeliverFn &&deliverFn) {
        if (!active || !bufSize || !numStored)
            return;
        releaseTo(static_cast<uint16_t>((headSn + bufSize) & kIwmRxReorderSnMask), deliverFn);
    }

    template <typename DeliverFn>
    void barRelease(uint16_t nssn, DeliverFn &&deliverFn) {
        if (!active || !bufSize)
            return;
        ++stats.barReleases;
        releaseTo(nssn, deliverFn);
        drainContiguous(deliverFn);
    }

    // Insert one de-aggregated MPDU belonging to this BA session. Takes
    // ownership of `frame`: either delivers it via `deliverFn`, drops it via
    // `freeFn`, or stores it in the window until missing predecessors arrive.
    template <typename DeliverFn, typename FreeFn>
    void insert(FrameT frame, size_t length, uint16_t sn, uint16_t nssn, bool oldSn,
                uint64_t nowUS, DeliverFn &&deliverFn, FreeFn &&freeFn) {
        if (!active || !bufSize) {
            ++stats.deliveredDirect;
            deliverFn(frame, length);
            return;
        }
        sn = static_cast<uint16_t>(sn & kIwmRxReorderSnMask);
        nssn = static_cast<uint16_t>(nssn & kIwmRxReorderSnMask);

        if (!valid) {
            if (oldSn) {
                ++stats.deliveredDirect;
                deliverFn(frame, length);
                return;
            }
            valid = true;
        }

        // Handle forward window jumps where NSSN or SN moved past [headSn, headSn + bufSize).
        const uint16_t nssnDist = rxSnDist(headSn, nssn);
        const uint16_t snDist = rxSnDist(headSn, sn);
        const bool nssnAhead = nssnDist >= bufSize && nssnDist < 2048;
        const bool snAhead = snDist >= bufSize && snDist < 2048;
        if (nssnAhead || snAhead) {
            ++stats.winJumps;
            const uint16_t minSn = rxSnLess(sn, nssn) ? sn : nssn;
            releaseTo(minSn, deliverFn);
            // If SN still exceeds the window (e.g. NSSN lagged behind a hole),
            // advance headSn just enough so `sn` fits cleanly in the window.
            const uint16_t remDist = rxSnDist(headSn, sn);
            if (remDist >= bufSize && remDist < 2048) {
                const uint16_t target = static_cast<uint16_t>((sn - bufSize + 1) & kIwmRxReorderSnMask);
                releaseTo(target, deliverFn);
            }
        }

        // Drop outdated frames below the window start or flagged OLD_SN.
        if (oldSn || rxSnLess(sn, headSn)) {
            ++stats.dupDropped;
            freeFn(frame);
            return;
        }

        // Fast path: nothing buffered and firmware NSSN allows immediate delivery.
        if (numStored == 0 && rxSnLess(sn, nssn)) {
            if (rxSnLessInWindow(headSn, nssn, bufSize))
                headSn = nssn;
            ++stats.deliveredDirect;
            deliverFn(frame, length);
            return;
        }

        // Fast path: nothing buffered and this frame is the exact window head
        // (covers NSSN lagging behind headSn after a reorder timeout).
        if (numStored == 0 && sn == headSn) {
            headSn = static_cast<uint16_t>((headSn + 1) & kIwmRxReorderSnMask);
            ++stats.deliveredDirect;
            deliverFn(frame, length);
            return;
        }

        const uint16_t idx = static_cast<uint16_t>(sn % bufSize);
        if (slots[idx].frame) {
            ++stats.dupDropped;
            freeFn(frame);
            return;
        }

        slots[idx].frame = frame;
        slots[idx].length = length;
        slots[idx].storedAtUS = nowUS;
        ++numStored;
        ++stats.buffered;

        releaseTo(nssn, deliverFn);
        drainContiguous(deliverFn);
    }

    // Expire holes older than `timeoutUS`, matching iwm_reorder_timer_expired().
    // Returns true if at least one slot was released.
    template <typename DeliverFn>
    bool expire(uint64_t nowUS, uint64_t timeoutUS, DeliverFn &&deliverFn) {
        if (!active || !bufSize || !numStored)
            return false;
        bool expired = false;
        bool cont = false;
        uint16_t targetSn = headSn;
        for (uint16_t i = 0; i < bufSize; ++i) {
            const uint16_t idx = static_cast<uint16_t>(((headSn + i) & kIwmRxReorderSnMask) % bufSize);
            if (!slots[idx].frame) {
                cont = false;
                continue;
            }
            const bool oldEnough = nowUS >= slots[idx].storedAtUS &&
                (nowUS - slots[idx].storedAtUS) >= timeoutUS;
            if (!cont && !oldEnough)
                break;
            expired = true;
            cont = true;
            targetSn = static_cast<uint16_t>((headSn + i + 1) & kIwmRxReorderSnMask);
        }
        if (!expired)
            return false;
        ++stats.timeouts;
        releaseTo(targetSn, deliverFn);
        drainContiguous(deliverFn);
        return true;
    }
};

} // namespace ItlAWDL
