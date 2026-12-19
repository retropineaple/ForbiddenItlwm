// SPDX-License-Identifier: GPL-2.0-or-later
#include "IwmAWDLRoc.hpp"
#include <cassert>
#include <cstring>
#include <cstdio>

using namespace ItlIwmAWDL;

int main()
{
    assert(rocSyncPlanRequested(true, 0));
    assert(rocSyncPlanRequested(true, 123456));
    assert(!rocSyncPlanRequested(false, 0));
    constexpr uint32_t permitted = 0x109;
    static_assert(rocChannelAllowed(permitted), "active 20 MHz");
    static_assert(!rocChannelAllowed(permitted | 0x10), "radar");
    static_assert(!rocChannelAllowed(0x101), "passive");
    static_assert(!rocChannelAllowed(0x009), "not 20 MHz");
    static_assert(!rocChannelAllowed(0x108), "invalid");
    static_assert(rocListenChannelAllowed(0x101), "passive receive-only channel");
    static_assert(!rocListenChannelAllowed(0x111), "radar receive channel");
    static_assert(!rocListenChannelAllowed(0x181), "DFS receive channel");
    static_assert(!rocListenChannelAllowed(0x001), "not 20 MHz");
    const uint8_t channels[] = {6, 40, 44, 149};
    const uint32_t flags[] = {permitted, permitted, 0x101, 0x101};
    assert(rocAllowedChannels(channels, flags, 4) == 1);
    assert(rocAllowedChannels(channels, flags, 2) == 1);
    assert(rocListenAllowedChannels(channels, flags, 4) == 7);
    assert(rocListenAllowedChannels(channels, flags, 2) == 1);
    assert(rocNextChannel(40, 0, 7) == 44);
    assert(rocNextChannel(40, 1, 7) == 149);
    assert(rocNextChannel(40, 2, 7) == 6);
    assert(rocNextChannel(100, 0, 1) == 6);
    assert(rocNextChannel(40, 0, 3) == 44 && rocNextChannel(40, 1, 3) == 6 &&
           rocNextChannel(40, 2, 3) == 44 && rocNextChannel(40, 3, 3) == 6);
    assert(rocNextChannel(153, 0, 7) == 149);
    assert(rocNextChannel(44, 0, 2) == 0);
    assert(rocNextChannel(1, 0, 0) == 0);
    const uint8_t requested[] = {149, 149, 44, 149, 6, 149, 44, 149, 44, 149, 44, 149, 0, 0, 0, 0};
    const auto plan = rocChannelPlan(requested, 16, 40, 7);
    assert(plan.first == 149 && plan.second == 44 && plan.requestedMask == 7);
    assert(rocChannelForCycle(plan, 0) == 149 && rocChannelForCycle(plan, 1) == 44 &&
           rocChannelForCycle(plan, 2) == 149);
    const auto txLimited = rocChannelPlan(requested, 16, 40, 1);
    assert(txLimited.first == 6 && txLimited.second == 0 && txLimited.requestedMask == 7);
    const auto fallback = rocChannelPlan(nullptr, 0, 40, 1);
    assert(fallback.first == 6 && !fallback.second);
    const uint8_t homeOnly[] = {48, 0, 0, 0, 0, 0, 48, 48, 0, 0, 0, 0, 0, 0, 48, 48};
    const auto noGuess = rocChannelPlan(homeOnly, 16, 48, 7);
    assert(!noGuess.first && !noGuess.second);
    const uint8_t nativePlan[] = {48, 0, 149, 0, 0, 149, 48, 48, 6, 0, 149, 0, 0, 149, 48, 48};
    const auto filtered = rocSyncPlan(nativePlan, 16, 48, 1, 7);
    const uint8_t expected[] = {48, 0, 149, 0, 0, 149, 48, 48, 6, 0, 149, 0, 0, 149, 48, 48};
    assert(memcmp(filtered.channels, expected, sizeof(expected)) == 0);
    assert(filtered.txSlots == (1U << 8) && filtered.requestedMask == 5);
    assert(rocSyncNextSlot(filtered, 48, 15, false) == 2);
    assert(rocSyncNextSlot(filtered, 48, 2, false) == 5);
    assert(rocSyncNextSlot(filtered, 48, 5, true) == 8);
    assert(rocSyncNextSlot(filtered, 48, 8, false) == 10);
    constexpr uint64_t eawUS = rocTxSlotUS;
    assert(rocTxPlanSlotAt(0) == 0);
    assert(rocTxPlanSlotAt(8 * eawUS + 1) == 8);
    assert(rocTxPlanSlotStartAfter(5 * eawUS + 60000, 7, 2) == 7 * eawUS);
    assert(rocTxPlanSlotStartAfter(8 * eawUS + 100, 0, 2) == 16 * eawUS);
    assert(rocTxPlanSlotStartAfter(8 * eawUS + 100, 8, 2) == 24 * eawUS);
    assert(rocTxPlanSlotStartAfter(8 * eawUS + 100, 9, 2) == 25 * eawUS);
    assert(rocTxPlanSlotStartAfter(0, 16, 2) == 0);
    const unsigned currentPlanSlot = rocTxPlanSlotAt(7 * eawUS + 100);
    const unsigned scheduledPlanSlot = rocSyncNextSlot(filtered, 48, currentPlanSlot, false, 2);
    assert(scheduledPlanSlot == 10);
    assert(rocTxPlanSlotAt(rocTxPlanSlotStartAfter(7 * eawUS + 100, scheduledPlanSlot, 2)) ==
           scheduledPlanSlot);
    const auto txOnlyPlan = rocSyncPlan(nativePlan, 16, 48, 1, 1);
    assert(txOnlyPlan.channels[2] == 0 && txOnlyPlan.channels[5] == 0 && txOnlyPlan.channels[8] == 6);
    assert(rocSyncNextSlot(txOnlyPlan, 48, 15, false) == 8);
    assert(rocSyncNextSlot(txOnlyPlan, 48, 8, true) == 8);
    const uint8_t fallbackSyncInput[16] = {6, 0, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 0, 0, 0, 0};
    const auto fallbackSync = rocSyncPlan(fallbackSyncInput, 16, 48, 1, 1);
    assert(rocSyncNextSlot(fallbackSync, 48, 15, false, 1) == 0);
    assert(rocSyncNextSlot(fallbackSync, 48, 15, false, 2) == 8);
    RocTxPreflight readyGate{true, true, true, true, true, true, true, true, true, true};
    assert(rocTxPreflightGateMask(readyGate) == 0);
    readyGate.planSlotAllowed = false;
    readyGate.homeMatches = false;
    assert(rocTxPreflightGateMask(readyGate) == (rocTxGatePlanSlot | rocTxGateHomeChannel));
    assert(rocTxContextGateMask({true, true, true}) == 0);
    assert(rocTxContextGateMask({false, true, false}) == rocTxGateNativeAddress);
    assert(rocTxContextGateMask({true, false, false}) ==
           (rocTxGateHomeMismatch | rocTxGateAddressMismatch));
    static_assert(rocDurationTU(100, 1) == 24, "short visit");
    static_assert(rocDurationTU(80, 1) == 0, "short DTIM interval");
    static_assert(rocDurationTU(100, 0) == 0, "unknown DTIM interval");
    static_assert(rocTxDtim(100, 1) && !rocTxDtim(90, 1) && !rocTxDtim(100, 0), "TX DTIM margin");
    static_assert(rocTxPlanCycleUS == 16 * rocTxSlotUS, "16-slot native sequence period");
    static_assert(rocTxWindowOpen(999, 1000), "bounded ROC before deadline");
    static_assert(!rocTxWindowOpen(1000, 1000), "bounded ROC expires at deadline");
    static_assert(!rocTxWindowOpen(1000, 0), "unstarted ROC stays closed");
    static_assert(rocTxWindowExpired(1000, 1000), "bounded ROC reports expiration");
    static_assert(!rocTxWindowExpired(1000000000, 0), "unstarted ROC has no expired deadline");
    static_assert(rocTxTestUS == 600000000, "experimental ROC TX remains bounded to ten minutes");
    static_assert(rocTxLeadUS == 48 * 1024 && rocTxDelayTU == 40 &&
                  rocTxLeadUS - rocTxDelayTU * 1024 == 8 * 1024,
                  "host gets a wider command lead while firmware START stays 8 TU before the peer slot");
    uint8_t slots[16];
    rocTxSchedule(44, 149, slots);
    for (unsigned i = 0; i < 16; ++i)
        assert(slots[i] == (i == 0 ? 44 : i == 8 ? 149 : 0));
    rocTxSchedule(44, 0, slots);
    assert(slots[0] == 44 && slots[8] == 44);

    constexpr uint64_t slot = 90000, sample = slot - rocTxLeadUS;
    constexpr uint32_t requestGP2 = UINT32_MAX - 1024;
    constexpr uint32_t startGP2 = uint32_t(requestGP2 + rocTxDelayTU * 1024);
    static_assert(rocTxAligned(sample, requestGP2, startGP2, slot), "GP2 wraps");
    static_assert(!rocTxAligned(sample, requestGP2, requestGP2 - 1, slot), "old START");
    static_assert(!rocTxAligned(sample, requestGP2, startGP2, slot + 12000), "window too early");
    static_assert(!rocTxAligned(sample + 8000, requestGP2, startGP2, slot), "late START");
    constexpr uint64_t earlySample = slot - rocTxLeadUS;
    static_assert(rocTxAligned(earlySample, 0, rocTxDelayTU * 1024, slot),
                  "firmware START leaves timer processing margin");
    static_assert(!rocTxAligned(earlySample, 0, (rocTxDelayTU + 1) * 1024, slot),
                  "reject START beyond configured delay");
    static_assert(rocTxCanPost(slot, slot, startGP2 + 4096, startGP2, 4000), "room to finish");
    static_assert(!rocTxCanPost(slot - 1, slot, startGP2 + 4096, startGP2, 4000), "before slot");
    static_assert(!rocTxCanPost(slot + rocTxSlotUS - 1000, slot, startGP2 + 4096, startGP2, 4000), "after final guard");
    static_assert(!rocTxCanPost(slot, slot, startGP2 - 1, startGP2, 4000), "device clock older than START");
    static_assert(!rocTxCanPost(slot, slot, startGP2 + 77000, startGP2, 4000), "device dwell nearly over");
    static_assert(rocTxEarlyUS(slot - 1500, slot) == 1500, "miss immediately before slot");
    static_assert(rocTxLatenessUS(slot - 1500, slot) == 0, "early miss is not late");
    static_assert(rocTxEarlyUS(slot + 3000, slot) == 0, "late miss is not early");
    static_assert(rocTxLatenessUS(slot + 3000, slot) == 3000, "miss after slot");
    static_assert(rocTxPlanSlotBit(0) == 1 && rocTxPlanSlotBit(15) == 0x8000,
                  "plan slot diagnostic bitmask");
    static_assert(rocTxPlanSlotBit(16) == 0, "invalid plan slot has no bit");
    static_assert(rocTxCompletionMatches(255, 255, 0, 255, 0, 1), "wrap after owned descriptor");
    static_assert(!rocTxCompletionMatches(254, 255, 0, 255, 0, 1), "foreign completion");
    static_assert(!rocTxCompletionMatches(255, 255, 0, 255, 255, 1), "SSN did not advance");
    static_assert(!rocTxCompletionMatches(255, 255, 0, 255, 0, 0), "already reclaimed");

    const uint8_t native[] = {2, 1, 2, 3, 4, 5};
    const auto command = rocCommand(44, 1, native, 0xf1e2d3c4, 24);
    const uint8_t wire[] = {
        4, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0,
        44, 0, 0, 0, 0, 0, 0, 0, 2, 1, 2, 3, 4, 5, 0, 0,
        0xc4, 0xd3, 0xe2, 0xf1, 20, 0, 0, 0, 24, 0, 0, 0,
    };
    assert(sizeof(command.bytes) == sizeof(wire));
    assert(memcmp(command.bytes, wire, sizeof(wire)) == 0);
    assert(rocCommand(6, 1, native, 1, 24).bytes[20] == 1);
    const auto tx = rocCommand(44, 1, native, requestGP2, rocTxDurationTU, rocTxDelayTU);
    assert(tx.bytes[36] == rocTxDelayTU && tx.bytes[40] == rocTxDurationTU);

    RocWindow window;
    window.notify({7, 1, 1, startGP2});
    assert(window.phase == RocWindow::Idle);
    window.phase = RocWindow::Submitted;
    window.notify({8, 1, 1});
    window.notify({7, 1, 1, startGP2});
    assert(window.phase == RocWindow::Submitted);
    window.reply(7, 0);
    assert(window.phase == RocWindow::Running && window.starts == 1 && window.startGp2 == startGP2);
    window.notify({8, 2, 1});
    window.notify({7, 1, 1});
    assert(window.starts == 1 && window.ends == 0 && window.phase == RocWindow::Running);
    window.notify({7, 2, 1, startGP2 + 24000});
    assert(window.ends == 1 && window.phase == RocWindow::Done && window.dwellUS == 24000);
    window = {};
    window.phase = RocWindow::Submitted;
    window.notify({9, 1, 1, UINT32_MAX - 999});
    window.notify({9, 2, 1, 23000});
    window.reply(9, 0);
    assert(window.starts == 1 && window.ends == 1 && window.phase == RocWindow::Done && window.dwellUS == 24000);
    window = {};
    window.phase = RocWindow::Submitted;
    window.reply(9, 1);
    assert(window.phase == RocWindow::Done && !window.starts);
    window = {};
    window.phase = RocWindow::Submitted;
    for (unsigned i = 0; i < 3; ++i)
        window.notify({9, 1, 1});
    window.reply(9, 0);
    assert(window.phase == RocWindow::Uncertain && !window.starts);
    std::puts("iwm AUX ROC channel policy, command bytes and notification ordering passed");
}
