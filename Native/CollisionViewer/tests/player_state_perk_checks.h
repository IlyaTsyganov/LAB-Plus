#pragma once

#include "../src/player_state_perks.h"
#include "player_state_idle_checks.h"
#include <stdexcept>

inline void perkChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    PerkProgress p;
    p.family = 0;
    check(p.step(1, false, true, false, 10) == PerkStep::Request, "one native cycle from verified owner");
    p.next = 10;
    check(p.step(1, false, true, false, 10) == PerkStep::Wait, "respect cooldown");
    p.next = 0;
    check(p.step(1, true, true, false, 10) == PerkStep::Wait, "never request twice after consumption");
    check(p.step(1, false, false, false, 10) == PerkStep::Cancel, "foreign owner before request");
    p.family = 1;
    check(p.step(1, true, true, false, 11) == PerkStep::Wait, "index alone is not acknowledgement");
    p.show = 12;
    check(p.step(1, true, false, true, 11) == PerkStep::Wait, "wait for native hands");
    p.show = 0;
    p.transition = true;
    check(p.step(1, true, false, true, 13) == PerkStep::Wait, "graph has not settled");
    p.transition = false;
    check(p.step(1, true, false, true, 14) == PerkStep::Confirm, "verified family and declarations");
    check(p.step(0, false, true, false, 14) == PerkStep::Request, "cycle from second family");
    idle_fixture::Image m;
    constexpr uintptr_t player = 0x1000, component = player + 0x3b40, item = 0x6000;
    constexpr uintptr_t available = 0x7000, active = 0x7100, groups = 0x7200, group = 0x8000;
    constexpr uintptr_t families = 0x9000, other = families + 0x130, extras = 0xa000;
    constexpr uintptr_t baseA = 0xb000, baseB = 0xc000, upgrade = 0xd000, mastery = 0xe000;
    constexpr uintptr_t first = 0x20000, second = 0x21000, alternate = 0x22000;
    constexpr uintptr_t upgraded = 0x23000, mastered = 0x24000;
    auto list = [&](uintptr_t at, uintptr_t data, int count) {
        m.put(at, data);
        m.put(at + 8, count);
        m.put(at + 12, count);
    };
    auto perk = [&](uintptr_t base, uintptr_t primary, uintptr_t secondary = 0) {
        const auto entries = base + 0x200, declaration = base + 0x300, modifiers = base + 0x500;
        m.put(base + 0x108, item);
        list(base + 0x118, entries, 1);
        m.put(entries, declaration);
        list(declaration + 0xd0, modifiers, secondary ? 2 : 1);
        m.put(modifiers + 8, 40);
        m.put(modifiers + 0x30, primary);
        m.put(modifiers + 0x98 + 8, 40);
        m.put(modifiers + 0x98 + 0x30, secondary);
    };
    m.put(component + 0x38, player);
    list(component + 0x50, available, 4);
    m.put(available, baseA);
    m.put(available + 8, baseB);
    m.put(available + 16, upgrade);
    m.put(available + 24, mastery);
    list(component + 0x68, active, 2);
    m.put(active, baseA);
    m.put(active + 16, upgrade);
    list(item + 0x318, groups, 1);
    m.put(groups, group);
    list(group + 0xa0, families, 2);
    m.put(families, baseA);
    m.put(other, baseB);
    m.put(baseA + 0x190, baseB);
    m.put(baseB + 0x190, baseA);
    list(other + 0x10, extras, 1);
    m.put(extras, upgrade);
    m.put(other + 0x28, mastery);
    perk(baseA, first);
    perk(baseB, second, alternate);
    perk(upgrade, upgraded);
    perk(mastery, mastered);
    auto resolve = [=](uintptr_t address) {
        if (address == first) return "first";
        if (address == second) return "second";
        if (address == alternate) return "alternate";
        if (address == upgraded) return "upgraded";
        if (address == mastered) return "mastered";
        return "";
    };
    auto select = [&](uint64_t current, uint64_t target) {
        return alternateFamily(m, player, item, current, target, resolve);
    };
    // These v13 keys include an absent mode and the order of the two overrides.
    constexpr auto a = UINT64_C(0x93251e328b304513), b = UINT64_C(0xa62bef6799afcbe5);
    PerkPair pair;
    check(alternateFamily(m, player, item, a, b, resolve, &pair) == 1 &&
        pair.active == baseA && pair.target == baseB, "single override to two declarations");
    m.put(baseB + 0x190, upgrade);
    check(!select(a, b), "one-way exclusion cannot authorize direct activation");
    m.put(baseB + 0x190, baseA);
    m.put(baseA + 0x18c, uint8_t{1});
    check(!select(a, b), "combo perks have a different activation path");
    m.put(baseA + 0x18c, uint8_t{});
    m.put(active, baseB);
    check(select(b, a) == 0, "two declarations back to a single override");
    m.put(active, baseA);
    check(select(modifierKey(0, first, resolve), modifierKey(second, second, resolve)) == 1,
        "secondary only to a shared override for both modes");
    check(!select(a, a) && !select(b, a) && !select(a, modifierKey(first, second, resolve)),
        "same, inactive or mixed-family keys cannot request a cycle");

    const auto bonus = modifierKey(second, upgraded, resolve);
    const auto master = modifierKey(mastered, alternate, resolve);
    check(select(a, bonus) == 1 && select(a, master) == 1, "owned upgrades and mastery contribute overrides");
    m.put(component + 0x58, 3);
    check(!select(a, master) && select(a, bonus) == 1, "locked mastery cannot supply an override");
    m.put(component + 0x58, 2);
    check(!select(a, bonus) && select(a, b) == 1, "locked upgrade cannot supply an override");
    m.put(component + 0x58, 1);
    check(!select(a, b), "missing second family");
    m.put(component + 0x58, 4);
    m.put(available + 16, baseA);
    check(!select(a, b), "duplicate base ownership");
    m.put(available + 16, upgrade);
    m.put(baseB + 0x108, item + 0x100);
    check(!select(a, b), "alternate belongs to another item");
    m.put(baseB + 0x108, item);

    m.put(active + 16, baseB);
    check(!select(a, b), "both families active");
    m.put(active + 16, baseA);
    check(!select(a, b), "duplicate active entry");
    m.put(component + 0x70, 0);
    check(!select(a, b), "neither family active");
    m.put(component + 0x70, 1);
    perk(mastery, first);
    check(!select(a, b), "ambiguous current override shared by both families");
    perk(mastery, mastered);
    check(select(a, b) == 1, "stable pair before the second read");
    auto changing = [&](uintptr_t address) {
        m.put(item + 0xaf0, uint8_t{1});
        return resolve(address);
    };
    check(!alternateFamily(m, player, item, a, b, changing), "switcher changed during resolution");
    check(!select(a, b), "disabled switcher");
}
