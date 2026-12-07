// SPDX-License-Identifier: GPL-3.0-only
// Preserve original contact-hash MULTISET and every authentication/header byte.
// Opt-in compatibility for the examined modern18-byte AirDrop layout only.
// Pure state/planning: no commands, callbacks, scanner, allocation or I/O.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
namespace BTLEAdv {
constexpr size_t kPresenceOrderSets = 32, kPresenceOrderKeys = 64, kPresenceOrderPending = 16,
                 kPresenceOrderCommand = 258;
constexpr uint64_t kPresenceOrderRetainNs = 120000000000ULL, kPresenceOrderAckNs = 10000000000ULL;
struct PresenceOrderKey {
    uint8_t address[6]{}, order[8]{}, multiset[8]{};
    uint32_t references{};
    uint64_t retireUntil{};
    bool used{};
};
struct PresenceOrderSet {
    uint8_t address[6]{}, key{255};
    uint64_t generation{};
    uint16_t pending{};
    bool addressKnown{}, parametersKnown{}, randomLegacy{};
};
struct PresenceOrderPending {
    uint8_t bytes[28]{};
    uint16_t opcode{}, length{};
    uint64_t serial{}, at{}, generation{};
    bool active{}, ambiguous{};
};
struct PresenceOrderGroup {
    uint32_t handles{};
    uint16_t members{}, completed{};
    bool active{}, valid{};
};
struct PresenceOrderStats {
    uint64_t plans{}, mapped{}, rewritten{}, unchanged{}, noAddress{}, unsupported{}, noOrder{}, capacity{}, stale{},
        resets{}, acknowledged{}, failed{}, ambiguous{}, invalid{}, USBCompleted{}, USBFailed{}, resourceFailed{},
        groupsConfirmed{}, groupCommandsConfirmed{}, groupsRejected{};
};
struct PresenceOrderState {
    PresenceOrderSet sets[kPresenceOrderSets]{};
    PresenceOrderKey keys[kPresenceOrderKeys]{};
    PresenceOrderPending pending[kPresenceOrderPending]{};
    PresenceOrderGroup groups[2]{};
    PresenceOrderStats stats{};
    uint64_t epoch{1}, serial{};
    uint8_t blocked{};
};
struct PresenceOrderPlan {
    uint8_t original[kPresenceOrderCommand]{}, replacement[kPresenceOrderCommand]{}, multiset[8]{};
    uint64_t epoch{}, generation{};
    uint16_t length{}, offset{};
    uint8_t handle{255};
    bool changed{};
};
enum class PresenceOrderFormat : uint8_t { Other, Unsupported, Standard };
inline void presenceOrderMultiset(const uint8_t *bytes, uint8_t *out) {
    uint16_t v[4];
    for (unsigned i = 0; i < 4; ++i)
        v[i] = uint16_t(uint16_t(bytes[i * 2]) << 8 | bytes[i * 2 + 1]);
    for (unsigned i = 1; i < 4; ++i)
        for (unsigned j = i; j && v[j] < v[j - 1]; --j) {
            const auto t = v[j];
            v[j] = v[j - 1];
            v[j - 1] = t;
        }
    for (unsigned i = 0; i < 4; ++i) {
        out[i * 2] = uint8_t(v[i] >> 8);
        out[i * 2 + 1] = uint8_t(v[i]);
    }
}
inline bool nextPresenceOrder(uint8_t *bytes) {
    uint16_t v[4];
    for (unsigned i = 0; i < 4; ++i)
        v[i] = uint16_t(uint16_t(bytes[i * 2]) << 8 | bytes[i * 2 + 1]);
    int i = 2;
    while (i >= 0 && v[i] >= v[i + 1])
        --i;
    if (i < 0)
        return false;
    int j = 3;
    while (v[j] <= v[i])
        --j;
    auto t = v[i];
    v[i] = v[j];
    v[j] = t;
    for (int a = i + 1, b = 3; a < b; ++a, --b) {
        t = v[a];
        v[a] = v[b];
        v[b] = t;
    }
    for (unsigned k = 0; k < 4; ++k) {
        bytes[k * 2] = uint8_t(v[k] >> 8);
        bytes[k * 2 + 1] = uint8_t(v[k]);
    }
    return true;
}
inline PresenceOrderFormat locatePresenceOrder(const uint8_t *b, size_t n, size_t transport, uint16_t &offset) {
    if (!b || n < 3 || b[0] != 0x37 || b[1] != 0x20)
        return PresenceOrderFormat::Other;
    if (n != transport || n < 7 || n > kPresenceOrderCommand || size_t(b[2]) + 3 != n || b[3] >= 32 || b[4] != 3 ||
        b[5] > 1 || size_t(b[6]) + 7 != n || b[6] > 31)
        return PresenceOrderFormat::Unsupported;
    bool found = false, appleSeen = false;
    uint16_t where = 0;
    for (size_t at = 7; at < n;) {
        const size_t count = b[at];
        if (!count) {
            for (size_t i = at; i < n; ++i)
                if (b[i])
                    return PresenceOrderFormat::Unsupported;
            break;
        }
        if (count > n - at - 1)
            return PresenceOrderFormat::Unsupported;
        if (count >= 3 && b[at + 1] == 0xff && b[at + 2] == 0x4c && b[at + 3] == 0) {
            if (appleSeen)
                return PresenceOrderFormat::Unsupported;
            appleSeen = true;
            bool airDrop = false;
            for (size_t sub = at + 4; sub < at + count + 1;) {
                if (at + count + 1 - sub < 2 || b[sub + 1] > at + count - 1 - sub)
                    return PresenceOrderFormat::Unsupported;
                airDrop |= b[sub] == 5;
                sub += size_t(b[sub + 1]) + 2;
            }
            if (!airDrop) {
                at += count + 1;
                continue;
            }
            if (found || count != 23 || b[at + 4] != 5 || b[at + 5] != 18)
                return PresenceOrderFormat::Unsupported;
            const auto *p = b + at + 6;
            if (p[0] != 0x40 || (p[1] | p[2] | p[3]) == 0 || p[4] || p[5] || p[6] || p[7] || (p[8] != 2 && p[8] != 3) ||
                p[17])
                return PresenceOrderFormat::Unsupported;
            where = uint16_t(at + 15);
            found = true;
        }
        at += count + 1;
    }
    if (!found)
        return PresenceOrderFormat::Other;
    offset = where;
    return PresenceOrderFormat::Standard;
}
inline uint64_t presenceOrderUntil(uint64_t now) {
    return now > UINT64_MAX - kPresenceOrderRetainNs ? UINT64_MAX : now + kPresenceOrderRetainNs;
}
inline void releasePresenceOrder(PresenceOrderState &s, uint8_t handle, uint64_t now) {
    auto &p = s.sets[handle];
    if (p.key < kPresenceOrderKeys) {
        auto &k = s.keys[p.key];
        k.references &= ~(uint32_t(1) << handle);
        if (!k.references)
            k.retireUntil = presenceOrderUntil(now);
    }
    p.key = 255;
}
inline void resetPresenceOrder(PresenceOrderState &s, uint64_t now) {
    for (unsigned h = 0; h < 32; ++h)
        releasePresenceOrder(s, uint8_t(h), now);
    for (auto &p : s.sets)
        p = {};
    for (auto &p : s.pending)
        p = {};
    for (auto &g : s.groups)
        g = {};
    s.blocked = 0;
    ++s.epoch;
    ++s.stats.resets;
}
inline uint8_t presenceOpcodeBit(uint16_t op) {
    return op == 0x2035 ? 1 : op == 0x2036 ? 2 : op == 0x203c ? 4 : op == 0x203d ? 8 : 0;
}
inline void invalidatePresenceMetadata(PresenceOrderState &s, uint16_t opcode, uint8_t h) {
    if (h >= 32)
        return;
    auto &p = s.sets[h];
    if (opcode == 0x2035)
        p.addressKnown = false;
    if (opcode == 0x2036)
        p.parametersKnown = false;
    ++p.generation;
}
inline void notePresenceOrderCommand(PresenceOrderState &s, const uint8_t *b, size_t n, size_t transport,
                                     uint64_t now) {
    if (!b || n < 3)
        return;
    const uint16_t op = uint16_t(b[0] | b[1] << 8);
    if (op == 0x0c03 && n == 3 && transport == 3) {
        resetPresenceOrder(s, now);
        return;
    }
    if (!presenceOpcodeBit(op))
        return;
    const size_t wanted = op == 0x2035 ? 10 : op == 0x2036 ? 28 : op == 0x203c ? 4 : 3;
    if (n != transport || n != wanted || size_t(b[2]) + 3 != n || (op != 0x203d && b[3] >= 32)) {
        ++s.stats.invalid;
        s.blocked |= presenceOpcodeBit(op);
        if (n >= 4)
            invalidatePresenceMetadata(s, op, b[3]);
        return;
    }
    PresenceOrderPending *slot = nullptr;
    bool duplicate = false;
    for (auto &p : s.pending) {
        if (!p.active && !slot)
            slot = &p;
        if (p.active && p.opcode == op) {
            p.ambiguous = true;
            duplicate = true;
        }
    }
    if (!slot) {
        ++s.stats.capacity;
        s.blocked |= presenceOpcodeBit(op);
        if (op != 0x203d)
            invalidatePresenceMetadata(s, op, b[3]);
        return;
    }
    *slot = {};
    slot->active = true;
    slot->opcode = op;
    slot->length = uint16_t(n);
    slot->serial = ++s.serial;
    slot->at = now;
    slot->ambiguous = duplicate;
    memcpy(slot->bytes, b, n);
    if (op != 0x203d) {
        slot->generation = s.sets[b[3]].generation;
        ++s.sets[b[3]].pending;
    }
    if (duplicate)
        ++s.stats.ambiguous;
    // Different sets commute, but an opcode-only event cannot identify one
    // member. Retain the entire group until every real completion is available.
    if (duplicate && (op == 0x2035 || op == 0x2036)) {
        auto &g = s.groups[op == 0x2035 ? 0 : 1];
        if (!g.active) {
            g = {};
            g.active = true;
            g.valid = true;
            for (const auto &p : s.pending)
                if (p.active && p.opcode == op) {
                    ++g.members;
                    const uint32_t bit = uint32_t(1) << p.bytes[3];
                    if (g.handles & bit)
                        g.valid = false;
                    g.handles |= bit;
                }
        } else {
            // Once results have begun, a new member could be racing those
            // results. Refuse the whole group rather than guessing attribution.
            if (g.completed)
                g.valid = false;
            ++g.members;
            const uint32_t bit = uint32_t(1) << b[3];
            if (g.handles & bit)
                g.valid = false;
            g.handles |= bit;
        }
    }
}
inline void applyPresenceOrderMetadata(PresenceOrderState &s, const PresenceOrderPending &p, uint64_t now) {
    const auto opcode = p.opcode;
    if (opcode == 0x203d) {
        for (const auto &other : s.pending)
            if (other.active)
                s.blocked = 15;
        for (unsigned h = 0; h < 32; ++h) {
            const auto generation = s.sets[h].generation;
            releasePresenceOrder(s, uint8_t(h), now);
            s.sets[h] = {};
            s.sets[h].generation = generation + 1;
        }
        return;
    }
    const uint8_t h = p.bytes[3];
    auto &v = s.sets[h];
    if (opcode == 0x2035) {
        if (!v.addressKnown || memcmp(v.address, p.bytes + 4, 6)) {
            releasePresenceOrder(s, h, now);
            memcpy(v.address, p.bytes + 4, 6);
        }
        // HCI address is little-endian; limit this mode to actual RPAs (01).
        v.addressKnown = (p.bytes[9] & 0xc0) == 0x40;
        ++v.generation;
    } else if (opcode == 0x2036) {
        const uint16_t properties = uint16_t(p.bytes[4] | p.bytes[5] << 8);
        const bool randomLegacy = (properties == 0x10 || properties == 0x12 || properties == 0x13) && p.bytes[13] == 1;
        if (!randomLegacy)
            releasePresenceOrder(s, h, now);
        v.parametersKnown = true;
        v.randomLegacy = randomLegacy;
        ++v.generation;
    } else if (opcode == 0x203c) {
        for (const auto &other : s.pending)
            if (other.active && other.length >= 4 && other.bytes[3] == h)
                s.blocked = 15;
        const auto generation = v.generation;
        releasePresenceOrder(s, h, now);
        v = {};
        v.generation = generation + 1;
    }
}
inline void acknowledgePresenceOrder(PresenceOrderState &s, uint16_t opcode, uint8_t status, bool complete,
                                     uint64_t now) {
    if (!presenceOpcodeBit(opcode))
        return;
    if (opcode == 0x2035 || opcode == 0x2036) {
        auto &g = s.groups[opcode == 0x2035 ? 0 : 1];
        if (g.active) {
            ++g.completed;
            if (!complete || status != 0)
                g.valid = false;
            if (g.completed < g.members)
                return;
            bool valid = g.valid && g.completed == g.members && !(s.blocked & presenceOpcodeBit(opcode));
            unsigned members = 0;
            for (const auto &p : s.pending)
                if (p.active && p.opcode == opcode) {
                    ++members;
                    if (p.generation != s.sets[p.bytes[3]].generation)
                        valid = false;
                    if (now < p.at || now - p.at > kPresenceOrderAckNs) {
                        valid = false;
                        s.blocked |= presenceOpcodeBit(opcode);
                    }
                }
            valid = valid && members == g.members;
            if (valid) {
                ++s.stats.groupsConfirmed;
                s.stats.groupCommandsConfirmed += members;
                s.stats.acknowledged += members;
            } else {
                ++s.stats.groupsRejected;
                s.stats.failed += members;
            }
            // No event is assigned to a handle. ALL successful results prove
            // ALL distinct-handle effects, regardless of their completion order.
            for (auto &pending : s.pending)
                if (pending.active && pending.opcode == opcode) {
                    const auto p = pending;
                    pending.active = false;
                    if (s.sets[p.bytes[3]].pending)
                        --s.sets[p.bytes[3]].pending;
                    if (valid)
                        applyPresenceOrderMetadata(s, p, now);
                    else
                        invalidatePresenceMetadata(s, opcode, p.bytes[3]);
                }
            g = {};
            return;
        }
    }
    PresenceOrderPending *oldest = nullptr;
    unsigned matches = 0;
    for (auto &p : s.pending)
        if (p.active && p.opcode == opcode) {
            ++matches;
            if (!oldest || p.serial < oldest->serial)
                oldest = &p;
        }
    if (!oldest) {
        ++s.stats.invalid;
        s.blocked |= presenceOpcodeBit(opcode);
        return;
    }
    const auto p = *oldest;
    oldest->active = false;
    if (opcode != 0x203d && s.sets[p.bytes[3]].pending)
        --s.sets[p.bytes[3]].pending;
    const bool valid = complete && status == 0 && matches == 1 && !p.ambiguous && now >= p.at &&
                       now - p.at <= kPresenceOrderAckNs && !(s.blocked & presenceOpcodeBit(opcode));
    if (!valid) {
        ++s.stats.failed;
        if (opcode != 0x203d)
            invalidatePresenceMetadata(s, opcode, p.bytes[3]);
        if (now < p.at || now - p.at > kPresenceOrderAckNs)
            s.blocked |= presenceOpcodeBit(opcode);
        return;
    }
    ++s.stats.acknowledged;
    applyPresenceOrderMetadata(s, p, now);
}
inline void notePresenceOrderEvents(PresenceOrderState &s, const uint8_t *b, size_t n, uint64_t now) {
    if (!b || n > 512) {
        ++s.stats.invalid;
        return;
    }
    for (size_t at = 0; at < n;) {
        if (n - at < 2 || size_t(b[at + 1]) + 2 > n - at || (b[at] == 0x0e && b[at + 1] < 3) ||
            (b[at] == 0x0f && b[at + 1] != 4)) {
            ++s.stats.invalid;
            s.blocked = 15;
            return;
        }
        if (b[at] == 0x0e && presenceOpcodeBit(uint16_t(b[at + 3] | b[at + 4] << 8)) && b[at + 1] < 4) {
            ++s.stats.invalid;
            s.blocked = 15;
            return;
        }
        at += size_t(b[at + 1]) + 2;
    }
    for (size_t at = 0; at < n;) {
        if (b[at] == 0x0e && b[at + 1] >= 4)
            acknowledgePresenceOrder(s, uint16_t(b[at + 3] | b[at + 4] << 8), b[at + 5], true, now);
        else if (b[at] == 0x0f)
            acknowledgePresenceOrder(s, uint16_t(b[at + 4] | b[at + 5] << 8), b[at + 2], false, now);
        at += size_t(b[at + 1]) + 2;
    }
}
inline bool presenceKeyProtected(const PresenceOrderKey &k, uint64_t now) {
    return k.used && (k.references || now < k.retireUntil);
}
inline bool presenceOrderAvailable(const PresenceOrderState &s, const uint8_t *order, const uint8_t *address,
                                   uint64_t now) {
    for (const auto &k : s.keys)
        if (presenceKeyProtected(k, now) && !memcmp(k.order, order, 8) && memcmp(k.address, address, 6))
            return false;
    return true;
}
inline bool planPresenceOrder(PresenceOrderState &s, const uint8_t *b, size_t n, size_t transport, uint64_t now,
                              PresenceOrderPlan &out) {
    uint16_t offset{};
    const auto format = locatePresenceOrder(b, n, transport, offset);
    if (format != PresenceOrderFormat::Standard) {
        if (format == PresenceOrderFormat::Unsupported)
            ++s.stats.unsupported;
        return false;
    }
    ++s.stats.plans;
    auto &p = s.sets[b[3]];
    uint8_t set[8];
    presenceOrderMultiset(b + offset, set);
    uint8_t order[8];
    memcpy(order, b + offset, 8);
    const bool pinned = p.key < kPresenceOrderKeys && s.keys[p.key].used &&
                        (s.keys[p.key].references & (uint32_t(1) << b[3])) && !memcmp(s.keys[p.key].multiset, set, 8);
    if (pinned)
        memcpy(order, s.keys[p.key].order, 8);
    else {
        if (!p.addressKnown || !p.parametersKnown || !p.randomLegacy || p.pending || s.blocked) {
            ++s.stats.noAddress;
            return false;
        }
        for (const auto &k : s.keys)
            if (presenceKeyProtected(k, now) && !memcmp(k.address, p.address, 6) && !memcmp(k.multiset, set, 8)) {
                memcpy(order, k.order, 8);
                break;
            }
        if (!presenceOrderAvailable(s, order, p.address, now)) {
            memcpy(order, set, 8);
            while (!presenceOrderAvailable(s, order, p.address, now) && nextPresenceOrder(order)) {
            }
            if (!presenceOrderAvailable(s, order, p.address, now)) {
                ++s.stats.noOrder;
                return false;
            }
        }
    }
    PresenceOrderPlan result{};
    result.epoch = s.epoch;
    result.generation = p.generation;
    result.handle = b[3];
    result.offset = offset;
    result.length = uint16_t(n);
    memcpy(result.multiset, set, 8);
    memcpy(result.original, b, n);
    memcpy(result.replacement, b, n);
    memcpy(result.replacement + offset, order, 8);
    result.changed = memcmp(result.original, result.replacement, n) != 0;
    out = result;
    return true;
}
inline bool commitPresenceOrder(PresenceOrderState &s, const PresenceOrderPlan &p, uint64_t now) {
    if (p.epoch != s.epoch || p.handle >= 32 || p.length > kPresenceOrderCommand || p.offset + 8 > p.length) {
        ++s.stats.stale;
        return false;
    }
    uint16_t offset{};
    uint8_t originalSet[8], replacementSet[8];
    if (locatePresenceOrder(p.original, p.length, p.length, offset) != PresenceOrderFormat::Standard ||
        offset != p.offset || p.original[3] != p.handle || memcmp(p.original, p.replacement, p.offset) ||
        memcmp(p.original + p.offset + 8, p.replacement + p.offset + 8, p.length - p.offset - 8)) {
        ++s.stats.stale;
        return false;
    }
    presenceOrderMultiset(p.original + p.offset, originalSet);
    presenceOrderMultiset(p.replacement + p.offset, replacementSet);
    if (memcmp(originalSet, p.multiset, 8) || memcmp(originalSet, replacementSet, 8) ||
        p.changed != (memcmp(p.original, p.replacement, p.length) != 0)) {
        ++s.stats.stale;
        return false;
    }
    auto &v = s.sets[p.handle];
    if (v.generation != p.generation) {
        ++s.stats.stale;
        return false;
    }
    const auto *order = p.replacement + p.offset;
    if (v.key < kPresenceOrderKeys && s.keys[v.key].used && (s.keys[v.key].references & (uint32_t(1) << p.handle)) &&
        !memcmp(s.keys[v.key].multiset, p.multiset, 8)) {
        if (memcmp(s.keys[v.key].order, order, 8)) {
            ++s.stats.stale;
            return false;
        }
    } else {
        if (!v.addressKnown || !v.parametersKnown || !v.randomLegacy || v.pending || s.blocked ||
            !presenceOrderAvailable(s, order, v.address, now)) {
            ++s.stats.stale;
            return false;
        }
        uint8_t index = 255;
        for (unsigned i = 0; i < kPresenceOrderKeys; ++i)
            if (presenceKeyProtected(s.keys[i], now) && !memcmp(s.keys[i].address, v.address, 6) &&
                !memcmp(s.keys[i].multiset, p.multiset, 8) && !memcmp(s.keys[i].order, order, 8)) {
                index = uint8_t(i);
                break;
            }
        if (index == 255)
            for (unsigned i = 0; i < kPresenceOrderKeys; ++i)
                if (!presenceKeyProtected(s.keys[i], now)) {
                    index = uint8_t(i);
                    break;
                }
        if (index == 255) {
            ++s.stats.capacity;
            return false;
        }
        releasePresenceOrder(s, p.handle, now);
        auto &k = s.keys[index];
        if (!presenceKeyProtected(k, now)) {
            k = {};
            k.used = true;
            memcpy(k.address, v.address, 6);
            memcpy(k.order, order, 8);
            memcpy(k.multiset, p.multiset, 8);
        }
        k.references |= uint32_t(1) << p.handle;
        v.key = index;
        ++v.generation;
        ++s.stats.mapped;
    }
    ++(p.changed ? s.stats.rewritten : s.stats.unchanged);
    return true;
}
} // namespace BTLEAdv
