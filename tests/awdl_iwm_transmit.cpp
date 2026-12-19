// SPDX-License-Identifier: GPL-2.0-or-later
#include <AWDLIwmTx.hpp>
#include <AWDLFrameBuilder.hpp>
#include <AWDLPeerProbe.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>

int main()
{
    using namespace ItlAWDL;
    assert(iwmSharedScheduleChannel(6));
    assert(iwmSharedScheduleChannel(40));
    assert(iwmSharedScheduleChannel(48));
    assert(iwmSharedScheduleChannel(149));
    assert(!iwmSharedScheduleChannel(52));
    assert(!iwmSharedScheduleChannel(0));
    constexpr uint8_t local[] = {2, 1, 2, 3, 4, 5};
    constexpr uint8_t other[] = {2, 1, 2, 3, 4, 6};
    uint8_t frame[128]{};
    size_t length = 0;

    const uint8_t sync[27] = {149};
    const LocalFrame action = {{2, 1, 2, 3, 4, 5}, {255, 255, 255, 255, 255, 255},
                               3, 0x123, 0, 0, sync, sizeof(sync), nullptr, 0};
    assert(buildLocalFrame(action, frame, sizeof(frame), &length) == BuildResult::Ready);
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::Action);
    assert(classifyIwmTx(frame, length, other) == IwmTxFrame::Invalid);
    for (size_t i = 0; i < length; ++i)
        assert(classifyIwmTx(frame, i, local) == IwmTxFrame::Invalid);
    assert(buildTransportProbe(local, 0, frame, sizeof(frame), &length) == BuildResult::Ready);
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::Invalid);

    uint8_t ethernet[54]{};
    memcpy(ethernet, other, 6);
    memcpy(ethernet + 6, local, 6);
    ethernet[12] = 0x86;
    ethernet[13] = 0xdd;
    ethernet[14] = 0x60;
    assert(buildDataFrameFromEthernet(ethernet, sizeof(ethernet), local, 15,
                                      frame, sizeof(frame), &length) == BuildResult::Ready);
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::UnicastData);
    assert(classifyIwmTx(frame, length + 4, local) == IwmTxFrame::Invalid);
    frame[1] = 0x40;
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::Invalid);
    frame[1] = 0;
    frame[16] ^= 1;
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::Invalid);
    ethernet[0] = 0x33;
    ethernet[1] = 0x33;
    assert(buildDataFrameFromEthernet(ethernet, sizeof(ethernet), local, 16,
                                      frame, sizeof(frame), &length) == BuildResult::Ready);
    assert(classifyIwmTx(frame, length, local) == IwmTxFrame::GroupData);

    static_assert(iwmTxLegacyMbps(IwmTxFrame::Action) == 6, "management uses 6 Mbps");
    static_assert(iwmTxLegacyMbps(IwmTxFrame::GroupData) == 6, "group data uses 6 Mbps");
    static_assert(iwmTxLegacyMbps(IwmTxFrame::UnicastData) == 24, "unicast data uses 24 Mbps");
    static_assert(iwmTxLegacyMbps(IwmTxFrame::UnicastData, false) == 6, "conservative unicast rate stays 6 Mbps");
    static_assert(iwmTxLegacyMbps(IwmTxFrame::Invalid) == 0, "invalid frames have no rate");
    static_assert(iwmRocUnicastRetryLimit == 4, "ROC unicast has a small retry budget");
    static_assert(iwmRocUnicastLifetimeUS == 8000 && iwmRocOtherLifetimeUS == 2000,
                  "ROC TX lifetimes remain bounded");
    static_assert(iwmTxResponseStatus(0xf083) == 0x83, "TX response failure status decodes");
    static_assert(iwmTxResponseTryCount(0xf083) == 15, "firmware retry count decodes");
    static_assert(iwmTxAntenna(2, 0) == 2, "chain B-only hardware must stay on B");
    static_assert(iwmTxAntenna(2, 1) == 2, "cannot pick a disallowed chain");
    static_assert(iwmTxAntenna(3, 2) == 2, "the permitted non-shared chain is preferred");
    static_assert(iwmTxAntenna(7, 0) == 1, "choose one antenna on multichain hardware");
    static_assert(iwmTxAntenna(0x80, 2) == 0, "no permitted chain means no transmission");
    puts("iwm AWDL TX classification and single-chain legacy rates: passed (offline only)");
}
