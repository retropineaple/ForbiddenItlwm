// BTLEAdvIrk.hpp (-btleadvirklist): bluetoothd's 0xFCE9 IRK sub-ops into standard resolving-list commands, and the
// marker's Command Complete into the vendor command's. Host mocks only: says nothing about the controller.
#include <BTLEAdvIrk.hpp>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace BTLEAdv;

int main() {
    // add: 02 | IRK | type | addr (HCI byte order, as _BCM_LEMetaAddIrk writes it)
    uint8_t add[3 + 24] = {0xe9, 0xfc, 24, 0x02};
    for (int i = 0; i < 16; ++i) add[4 + i] = uint8_t(0xa0 + i);
    add[20] = 0;                                   // public identity
    const uint8_t addr[6] = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66};
    memcpy(add + 21, addr, 6);
    IrkTranslation t = translateIrkCommand(add, sizeof(add));
    assert(t.kind == kIrkAdd && t.length == 42);
    assert(t.command[0] == 0x27 && t.command[1] == 0x20 && t.command[2] == 39);
    assert(t.command[3] == 0 && !memcmp(t.command + 4, addr, 6));
    for (int i = 0; i < 16; ++i) assert(t.command[10 + i] == 0xa0 + i);
    for (int i = 0; i < 16; ++i) assert(t.command[26 + i] == 0);   // local IRK zero
    // Paired Device Privacy Mode command (0x204e): public identity, same address, mode = 0x01 (Device Privacy)
    assert(t.privacyLength == 11);
    assert(t.privacyCommand[0] == 0x4e && t.privacyCommand[1] == 0x20 && t.privacyCommand[2] == 8);
    assert(t.privacyCommand[3] == 0 && !memcmp(t.privacyCommand + 4, addr, 6) && t.privacyCommand[10] == kPrivacyModeDevice);
    add[20] = 1;                                   // random static identity
    t = translateIrkCommand(add, sizeof(add));
    assert(t.command[3] == 1 && t.privacyLength == 11 && t.privacyCommand[3] == 1 && t.privacyCommand[10] == 0x01);
    add[20] = 7;                                   // anything non-zero is random, as bluetoothd's bool
    t = translateIrkCommand(add, sizeof(add));
    assert(t.command[3] == 1 && t.privacyLength == 11 && t.privacyCommand[3] == 1 && t.privacyCommand[10] == 0x01);

    // add with all-zero peer IRK: skipped (answered with success, nothing sent to resolving list)
    uint8_t zeroAdd[3 + 24] = {0xe9, 0xfc, 24, 0x02};
    zeroAdd[20] = 0;
    memcpy(zeroAdd + 21, addr, 6);
    t = translateIrkCommand(zeroAdd, sizeof(zeroAdd));
    assert(t.kind == kIrkSkip && t.length == 0 && t.privacyLength == 0);
    // A single non-zero byte in the IRK makes it a real add.
    zeroAdd[19] = 0x01;
    t = translateIrkCommand(zeroAdd, sizeof(zeroAdd));
    assert(t.kind == kIrkAdd && t.length == 42 && t.privacyLength == 11);

    // remove: 03 | type | addr
    uint8_t rem[3 + 8] = {0xe9, 0xfc, 8, 0x03, 0x00};
    memcpy(rem + 5, addr, 6);
    t = translateIrkCommand(rem, sizeof(rem));
    assert(t.kind == kIrkRemove && t.length == 10 && t.privacyLength == 0);
    assert(t.command[0] == 0x28 && t.command[1] == 0x20 && t.command[2] == 7 && t.command[3] == 0);
    assert(!memcmp(t.command + 4, addr, 6));

    // clear: 04
    const uint8_t clr[4] = {0xe9, 0xfc, 1, 0x04};
    t = translateIrkCommand(clr, sizeof(clr));
    assert(t.kind == kIrkClear && t.length == 3 && t.privacyLength == 0 &&
           t.command[0] == 0x29 && t.command[1] == 0x20 && t.command[2] == 0);

    // Not ours: other opcodes pass.
    const uint8_t reset[3] = {0x03, 0x0c, 0};
    assert(translateIrkCommand(reset, sizeof(reset)).kind == kIrkNone);
    const uint8_t otherVendor[4] = {0xe8, 0xfc, 1, 0x02};
    assert(translateIrkCommand(otherVendor, sizeof(otherVendor)).kind == kIrkNone);
    assert(translateIrkCommand(nullptr, 0).kind == kIrkNone);

    // 0xFCE9 but not a sub-op this knows, or truncated: unknown (sent nowhere, answered "unsupported").
    const uint8_t fast[4] = {0xe9, 0xfc, 1, 0x05};
    t = translateIrkCommand(fast, sizeof(fast));
    assert(t.kind == kIrkUnknown && t.length == 0 && t.privacyLength == 0);
    uint8_t shortAdd[3 + 24];
    memcpy(shortAdd, add, sizeof(shortAdd));
    shortAdd[2] = 23;
    assert(translateIrkCommand(shortAdd, sizeof(shortAdd)).kind == kIrkUnknown);
    assert(translateIrkCommand(add, 20).kind == kIrkUnknown);          // length says 24, only 17 there
    const uint8_t empty[3] = {0xe9, 0xfc, 0};
    assert(translateIrkCommand(empty, sizeof(empty)).kind == kIrkUnknown);
    uint8_t longRem[3 + 9] = {0xe9, 0xfc, 9, 0x03};
    assert(translateIrkCommand(longRem, sizeof(longRem)).kind == kIrkUnknown);

    // The marker's completion (Read Local Version, 12 parameter bytes) becomes 0xFCE9's, num packets kept.
    uint8_t ev[14] = {0x0e, 12, 0x01, 0x01, 0x10, 0x00, 0x0c, 0x34, 0x12, 0x0c, 0x02, 0x00, 0x78, 0x56};
    bool matched = false;
    size_t n = rewriteIrkMarker(ev, sizeof(ev), 0x00, &matched);
    assert(matched && n == 6 && ev[0] == 0x0e && ev[1] == 4 && ev[2] == 0x01 && ev[3] == 0xe9 && ev[4] == 0xfc && ev[5] == 0x00);
    uint8_t ev2[14] = {0x0e, 12, 0x01, 0x01, 0x10, 0x00};
    assert(rewriteIrkMarker(ev2, sizeof(ev2), 0x1f, &matched) == 6 && matched && ev2[5] == 0x1f);
    // A 6-byte error completion for 0x1001 keeps length 6, but must still report matched = true and rewrite opcode/status.
    uint8_t evShortErr[6] = {0x0e, 4, 0x01, 0x01, 0x10, 0x0c};
    assert(rewriteIrkMarker(evShortErr, sizeof(evShortErr), 0x00, &matched) == 6 && matched &&
           evShortErr[3] == 0xe9 && evShortErr[4] == 0xfc && evShortErr[5] == 0x00);
    // Anything else is left alone.
    uint8_t other[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x00};
    assert(rewriteIrkMarker(other, sizeof(other), 0, &matched) == 6 && !matched && other[3] == 0x27);
    uint8_t status[7] = {0x0f, 4, 0x00, 0x01, 0x01, 0x10, 0};      // Command Status, not Complete
    assert(rewriteIrkMarker(status, sizeof(status), 0) == 7 && status[0] == 0x0f);
    uint8_t tiny[5] = {0x0e, 3, 1, 0x01, 0x10};
    assert(rewriteIrkMarker(tiny, sizeof(tiny), 0) == 5);
    assert(rewriteIrkMarker(nullptr, 0, 0) == 0);

    // Status of the standard commands' own completions.
    assert(irkCompletionStatus(other, sizeof(other), kOpResolvingAdd) == 0);
    uint8_t refused[6] = {0x0e, 4, 0x01, 0x2d, 0x20, 0x0c};
    assert(irkCompletionStatus(refused, sizeof(refused), kOpResolutionEnable) == 0x0c);
    assert(irkCompletionStatus(refused, sizeof(refused), kOpResolvingAdd) == -1);
    uint8_t privOkEv[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x00};
    uint8_t privRefusedEv[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x0c};
    assert(irkCompletionStatus(privOkEv, sizeof(privOkEv), kOpPrivacyMode) == 0x00);
    assert(irkCompletionStatus(privRefusedEv, sizeof(privRefusedEv), kOpPrivacyMode) == 0x0c);
    assert(irkCompletionStatus(privOkEv, sizeof(privOkEv), kOpResolvingAdd) == -1);
    assert(irkCompletionStatus(tiny, sizeof(tiny), kOpReadLocalVersion) == -1);
    // The answer bluetoothd gets is the controller's: a refused add (0x0c) reaches it as 0x0c, not as success.
    {
        IrkMarkerQueue q {};
        const uint8_t addOk[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x00};
        const uint8_t addRefused[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x0c};
        const uint8_t removeOk[6] = {0x0e, 4, 0x01, 0x28, 0x20, 0x00};
        const uint8_t clearRefused[6] = {0x0e, 4, 0x01, 0x29, 0x20, 0x0c};
        const uint8_t enableOk[6] = {0x0e, 4, 0x01, 0x2d, 0x20, 0x00};
        const uint8_t privacyOk[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x00};
        uint8_t s = 0xff;
        // Nothing pending: a resolving-list completion this didn't ask for is ignored, no marker to take.
        assert(noteIrkCommandCompletion(q, addRefused, 6) == -1 && !takeIrkMarker(q, s));
        assert(!irkWantsEvents(q));                                     // reads pass through untouched (#62)
        // Command answered before the sender got back from sendExtra: the reserved slot still gets it.
        IrkMarkerSlot a = reserveIrkMarker(q, true);
        assert(a.index >= 0 && q.count == 1 && irkWantsEvents(q));    // reserved before the command goes out
        assert(noteIrkCommandCompletion(q, enableOk, 6) == -1);       // 0x202d's completion isn't the add's
        assert(noteIrkCommandCompletion(q, privacyOk, 6) == -1);      // 0x204e's completion isn't the add's
        assert(noteIrkCommandCompletion(q, addRefused, 6) == 0x0c);
        assert(takeIrkMarker(q, s) && s == 0x0c && q.refused == 1 && q.missed == 0 && q.count == 0);
        assert(!irkWantsEvents(q));                                     // answered: back to passing reads through
        // Skipped all-zero IRK add: reserved with waitForCommand = false, answered with 0x00 (neither refused nor missed).
        a = reserveIrkMarker(q, false);
        assert(a.index >= 0 && irkWantsEvents(q) && takeIrkMarker(q, s) && s == 0x00 && q.refused == 1 && q.missed == 0 && q.count == 0);
        assert(!irkWantsEvents(q));
        // Two in flight, answered in order: each slot gets its own command's status.
        a = reserveIrkMarker(q, true);
        IrkMarkerSlot b = reserveIrkMarker(q, true);
        assert(noteIrkCommandCompletion(q, addOk, 6) == 0 && noteIrkCommandCompletion(q, clearRefused, 6) == 0x0c);
        assert(noteIrkCommandCompletion(q, removeOk, 6) == -1);       // no slot left waiting
        assert(takeIrkMarker(q, s) && s == 0x00 && takeIrkMarker(q, s) && s == 0x0c && q.refused == 2);
        // Settled by the sender (failed send, unknown sub-op): not waiting, its status kept.
        a = reserveIrkMarker(q, true);
        settleIrkMarker(q, a, 0x1f);
        assert(noteIrkCommandCompletion(q, addOk, 6) == -1);
        assert(takeIrkMarker(q, s) && s == 0x1f);
        a = reserveIrkMarker(q, false);
        settleIrkMarker(q, a, 0x11);
        assert(takeIrkMarker(q, s) && s == 0x11 && q.refused == 4);
        // Marker answered with no completion seen for its command: success, as before, and counted.
        a = reserveIrkMarker(q, true);
        assert(takeIrkMarker(q, s) && s == 0x00 && q.missed == 1);
        // A marker that couldn't be sent leaves the queue; a cleared queue ignores slots from before.
        a = reserveIrkMarker(q, true);
        dropIrkMarker(q, a);
        assert(q.count == 0);
        a = reserveIrkMarker(q, true);
        clearIrkMarkers(q);
        b = reserveIrkMarker(q, true);
        settleIrkMarker(q, a, 0x1f);                                    // old generation: no effect
        dropIrkMarker(q, a);
        assert(q.count == 1 && q.waiting[b.index] && noteIrkCommandCompletion(q, addOk, 6) == 0);
        assert(takeIrkMarker(q, s) && s == 0x00);
        // Full: no slot, so nothing goes to the controller.
        for (int i = 0; i < IrkMarkerQueue::kCap; ++i)
            assert(reserveIrkMarker(q, true).index >= 0);
        assert(reserveIrkMarker(q, true).index == -1 && q.count == IrkMarkerQueue::kCap);
        // Wraps around: oldest first after the head moves.
        for (int i = 0; i < 5; ++i)
            assert(takeIrkMarker(q, s));
        for (int i = 0; i < 5; ++i)
            assert(reserveIrkMarker(q, true).index >= 0);
        for (int i = 0; i < IrkMarkerQueue::kCap - 1; ++i)
            assert(noteIrkCommandCompletion(q, addOk, 6) == 0);
        assert(noteIrkCommandCompletion(q, addRefused, 6) == 0x0c);
        for (int i = 0; i < IrkMarkerQueue::kCap - 1; ++i)
            assert(takeIrkMarker(q, s) && s == 0x00);
        assert(takeIrkMarker(q, s) && s == 0x0c && q.count == 0);
    }
    // Rewriting the final real command's own completion into 0xFCE9 (<= 3 cmds per add, 1 per remove/clear).
    {
        IrkMarkerQueue q {};
        bool m = false;
        assert(!irkWantsEvents(q));
        // 1st add: 0x2027 -> 0x204e -> 0x202d (rewritten to 0xFCE9 with 0x2027's status).
        IrkMarkerSlot s0 = reserveIrkMarker(q, true, kOpResolutionEnable, false);
        assert(s0.index >= 0 && q.count == 1 && irkWantsEvents(q));
        uint8_t evAdd[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x00};
        uint8_t evPriv[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x00};
        uint8_t evEn[6] = {0x0e, 4, 0x01, 0x2d, 0x20, 0x00};
        assert(rewriteIrkQueueHead(q, evAdd, 6, &m) == 6 && !m);
        assert(noteIrkCommandCompletion(q, evAdd, 6) == 0x00 && irkWantsEvents(q));
        assert(rewriteIrkQueueHead(q, evPriv, 6, &m) == 6 && !m);
        assert(noteIrkCommandCompletion(q, evPriv, 6) == -1 && irkWantsEvents(q));
        assert(rewriteIrkQueueHead(q, evEn, 6, &m) == 6 && m && evEn[3] == 0xe9 && evEn[4] == 0xfc && evEn[5] == 0x00);
        assert(q.count == 0 && q.refused == 0 && q.missed == 0 && !irkWantsEvents(q));

        // 2nd add refused by controller (0x0c on 0x2027, 0x204e rewritten carrying 0x0c).
        s0 = reserveIrkMarker(q, true, kOpPrivacyMode, false);
        uint8_t evAddRef[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x0c};
        uint8_t evPriv2[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x00};
        assert(rewriteIrkQueueHead(q, evAddRef, 6, &m) == 6 && !m);
        assert(noteIrkCommandCompletion(q, evAddRef, 6) == 0x0c);
        assert(rewriteIrkQueueHead(q, evPriv2, 6, &m) == 6 && m && evPriv2[3] == 0xe9 && evPriv2[4] == 0xfc && evPriv2[5] == 0x0c);
        assert(q.count == 0 && q.refused == 1 && q.missed == 0 && !irkWantsEvents(q));

        // Remove (0x2028) followed by Add (0x204e): remove uses its own status and pops before add's 0x2027.
        IrkMarkerSlot sRem = reserveIrkMarker(q, false, kOpResolvingRemove, true);
        IrkMarkerSlot sAdd = reserveIrkMarker(q, true, kOpPrivacyMode, false);
        assert(sRem.index >= 0 && sAdd.index >= 0 && q.count == 2);
        uint8_t evRem[6] = {0x0e, 4, 0x01, 0x28, 0x20, 0x0c};
        assert(rewriteIrkQueueHead(q, evRem, 6, &m) == 6 && m && evRem[3] == 0xe9 && evRem[4] == 0xfc && evRem[5] == 0x0c);
        assert(q.count == 1 && q.refused == 2 && q.waiting[sAdd.index] && irkWantsEvents(q));
        uint8_t evAddOk[6] = {0x0e, 4, 0x01, 0x27, 0x20, 0x00};
        uint8_t evPrivOk[6] = {0x0e, 4, 0x01, 0x4e, 0x20, 0x00};
        assert(rewriteIrkQueueHead(q, evAddOk, 6, &m) == 6 && !m && noteIrkCommandCompletion(q, evAddOk, 6) == 0);
        assert(rewriteIrkQueueHead(q, evPrivOk, 6, &m) == 6 && m && evPrivOk[3] == 0xe9 && evPrivOk[4] == 0xfc && evPrivOk[5] == 0x00);
        assert(q.count == 0 && q.missed == 0 && !irkWantsEvents(q));

        // Clear (0x2029) uses its own status (0x00).
        assert(reserveIrkMarker(q, false, kOpResolvingClear, true).index >= 0);
        uint8_t evClr[6] = {0x0e, 4, 0x01, 0x29, 0x20, 0x00};
        assert(rewriteIrkQueueHead(q, evClr, 6, &m) == 6 && m && evClr[3] == 0xe9 && evClr[4] == 0xfc && evClr[5] == 0x00);
        assert(q.count == 0 && q.refused == 2 && q.missed == 0 && !irkWantsEvents(q));

        // Fallback to 0x1001 marker when sendExtra(0x2027) fails: expectedOp switches to kOpReadLocalVersion.
        s0 = reserveIrkMarker(q, true, kOpResolutionEnable, false);
        settleIrkMarker(q, s0, 0x1f, kOpReadLocalVersion);
        uint8_t evEnNoMatch[6] = {0x0e, 4, 0x01, 0x2d, 0x20, 0x00};
        assert(rewriteIrkQueueHead(q, evEnNoMatch, 6, &m) == 6 && !m && q.count == 1 && irkWantsEvents(q));
        uint8_t evMark[14] = {0x0e, 12, 0x01, 0x01, 0x10, 0x00};
        assert(rewriteIrkQueueHead(q, evMark, sizeof(evMark), &m) == 6 && m &&
               evMark[3] == 0xe9 && evMark[4] == 0xfc && evMark[5] == 0x1f && q.count == 0 && q.refused == 3 &&
               !irkWantsEvents(q));
    }
    puts("BTLEAdvIrk: FCE9 add/remove/clear translation, unknown sub-ops, marker rewrite, controller's answers: passed (host mocks only)");
    return 0;
}
