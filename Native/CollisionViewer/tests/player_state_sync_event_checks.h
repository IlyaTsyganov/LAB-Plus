#pragma once

#include "../src/player_state_sync_events.h"
#include "player_state_sync_checks.h"
#include <stdexcept>

inline void syncEventChecks() {
    using namespace player11;
    using Image = sync_fixture::Image;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    Image m;
    constexpr uintptr_t web = Image::webAddress, models = Image::model, baseLeaf = Image::leafAddress;
    constexpr uintptr_t webDecl = 0x28000, info = 0x29000, baseDecl = 0x2a000, otherDecl = 0x2b000;
    constexpr uintptr_t parent = 0x2c000, entries = 0x2d000, rows = 0x2e000;
    constexpr uintptr_t otherLeaf = 0x2f000, empty = 0x30000;
    auto setList = [&](uintptr_t at, uintptr_t first, int count) {
        m.put(at, first);
        m.put(at + 8, count);
        m.put(at + 12, count);
    };
    m.put(web + 0x358, webDecl);
    setList(web + 0x3a0, models, 4);
    setList(webDecl + 0xf0, info, 4);
    m.put(info + 8, baseDecl);
    m.put(info + 3 * 16 + 8, otherDecl);
    m.put(models + 2 * 128, empty);
    m.put(empty + 0xc, uint8_t{2});
    m.put(models + 3 * 128, otherLeaf);
    m.put(otherDecl + 0xb8, parent);
    setList(parent + 0x298, entries, 1);
    m.put(entries, otherLeaf + 0x300);
    setList(entries + 8, rows, 2);
    m.put(rows + 0x34, 4.5f);
    m.put(rows + 0x38, int16_t{179});
    m.put(rows + 0x40, uint32_t{701});
    m.put(rows + 88 + 0x34, 4.f);
    m.put(rows + 88 + 0x53, uint8_t{1});
    auto setFrame = [&](uintptr_t leaf, int frame) {
        m.leaf(leaf, Image::tick - frame * 33332, 90, float(frame));
        m.put(leaf + 0x1d, uint8_t{});
    };
    setFrame(baseLeaf, 3);
    setFrame(otherLeaf, 3);
    auto sample = [&] {
        return sampleSyncEvents(m, Image::sync, Image::tick, [=](uintptr_t anim) {
            return anim == baseLeaf + 0x100 ? "base.motion" : "other.motion";
        });
    };
    const auto before = m.bytes;
    std::vector<uintptr_t> nodes;
    auto saved = sampleSyncEvents(m, Image::sync, Image::tick, [=](uintptr_t anim) {
        return anim == baseLeaf + 0x100 ? "base.motion" : "other.motion";
    }, nullptr, &nodes);
    check(nodes == std::vector<uintptr_t>{baseLeaf, otherLeaf}, "live node order excludes empty models");
    check(saved && saved->models == 4 && saved->leaves.size() == 2 && saved->silent.size() == 1 &&
        saved->markers.size() == 1 && saved->markers.front().leaf == 1 && m.bytes == before,
        "read the secondary model's inherited event without changing the graph");
    setFrame(baseLeaf, 6);
    setFrame(otherLeaf, 4);
    auto adjacent = sample();
    check(adjacent && saved->sameInterval(*adjacent), "a disabled event does not split the interval");
    setFrame(otherLeaf, 5);
    auto after = sample();
    check(after && !saved->sameInterval(*after) && !after->sameInterval(*saved),
        "crossing a secondary model event in either direction is unsafe");
    m.put(rows + 0x34, 5.f);
    auto on = sample();
    setFrame(otherLeaf, 4);
    auto prior = sample();
    check(on && prior && !on->sameInterval(*prior), "an exact marker frame belongs to the later interval");
    m.bytes = before;
    m.put(rows + 0x40, uint32_t{702});
    auto replaced = sample();
    check(replaced && !saved->sameInterval(*replaced), "different event with the same frame and number");
    m.bytes = before;
    m.put(empty + 0x1e, uint8_t{2});
    auto restarted = sample();
    check(restarted && !saved->sameInterval(*restarted), "empty input reinitialized");
    m.bytes = before;
    m.put(otherLeaf + 0x18, 0.f);
    check(!sample(), "a muted leaf with an enabled event must not disappear from the checks");
    m.put(rows + 0x53, uint8_t{1});
    auto muted = sample();
    check(muted && muted->silent.size() == 2 && muted->markers.empty() && !saved->sameInterval(*muted),
        "a muted eventless leaf retains its identity");
    m.bytes = before;
    m.put(rows + 0x3a, int16_t{3});
    check(!sample(), "an event range is not a point");
    m.bytes = before;
    m.put(otherLeaf + 0x48, 4.f);
    check(!sample(), "reject an event cursor inconsistent with the leaf clock");
    m.bytes = before;
    m.put(webDecl + 0xf8, 3);
    check(!sample(), "truncated model declarations");
    m.bytes = before;
    m.put(parent + 0xb8, otherDecl);
    check(!sample(), "cyclic animation declaration");
    m.bytes = before;
    m.unstable = rows + 0x34;
    check(!sample(), "marker changed during observation");
    check(!syncEventLayoutMatches(GraphLookup{}), "missing sync metadata");
}
