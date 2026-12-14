#pragma once

#include "native_profile.h"
#include "player_state_code.h"
#include "player_state_event_capture.h"
#include "player_state_hud.h"

namespace player11 {
inline bool eventLayoutMatches(const GraphLookup& lookup) {
    return lookup("idEvent").size == 0x100 && lookup("idEventDef").size == 0x60 &&
        lookup("idEventArg").size == 24 && lookup("idEventReceiver").size == 0x38 &&
        hudField(lookup, "idEvent", "eventdef", "idEventDef*", 0x10, 8) &&
        hudField(lookup, "idEvent", "args", "idEventArg[8]", 0x18, 192) &&
        hudField(lookup, "idEvent", "time", timeType, 0xf0, 8) &&
        hudField(lookup, "idEvent", "object", "idEventReceiver*", 0xf8, 8) &&
        hudField(lookup, "idEventDef", "numargs", "int", 0x2c, 4) &&
        hudField(lookup, "idEventDef", "eventnum", "int", 0x34, 4);
}

template<class Memory>
std::optional<EventQueue> sampleEvents(const Memory& memory, uintptr_t base, const GraphLookup& lookup,
    const LevelIdentity& level, const WorldFrame& world) {
    // The heap itself is not reflected. Verify the map owner, enqueue
    // operation and scaled-clock dispatch loop before interpreting any rows.
    if (!level || !event_detail::readableRange(base, kProfile11.imageSize) || !eventLayoutMatches(lookup) ||
        !playerCodeMatches(memory, base + 0xb62d56, 35, 0xcc5e20c0d221063dull) ||
        !playerCodeMatches(memory, base + 0x128a760, 254, 0x70e2d589a6ed6f5full) ||
        !playerCodeMatches(memory, base + 0x128a91e, 198, 0x4e0b3f8c2795b938ull)) return {};
    return event_detail::capture(memory, base, level.map, kProfile11.mapEntitiesOffset, world, [&] {
        const auto clock = readGameTimerClock(memory, base, kProfile11, level, flame);
        return clock.valid && clock.ticks == world.tick && readLevelIdentity(memory, base, kProfile11) == level;
    });
}
}
