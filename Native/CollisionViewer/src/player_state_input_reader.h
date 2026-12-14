#pragma once

#include "player_state_code.h"
#include "player_state_layout.h"

namespace player11 {
inline bool inputLayoutMatches(const GraphLookup& lookup) {
    auto field = [&](const char* type, const char* key, uint32_t offset, uint32_t size) {
        const auto& schema = lookup(type);
        const auto* member = enemyTelemetryField(schema, key);
        return schema.complete && member && member->offset == offset && member->size == size &&
            offset + size <= schema.size;
    };
    return lookup("idUserCmd").size == 152 && field("idUserCmd", "gameTime", 0, 8) &&
        field("idUserCmd", "fromBot", 8, 1) && field("idUserCmd", "inhibited", 9, 1) &&
        field("idUserCmd", "buttons", 16, 8) && field("idUserCmd", "forwardmove", 24, 1) &&
        field("idUserCmd", "rightmove", 25, 1) && field("idUserCmd", "upmove", 26, 1) &&
        field("idUCmdTracker", "prevcmd", 0, 152) && field("idUCmdTracker", "usercmd", 152, 152) &&
        field("gameFrameParms_t", "isClient", 14, 1) && field("gameFrameParms_t", "isDemoPlaying", 15, 1) &&
        field("gameFrameParms_t", "isDemoRecording", 16, 1) && field("gameFrameParms_t", "isDemoStarting", 17, 1) &&
        field("gameFrameParms_t", "advanceTime", 19, 1) &&
        field("gameFrameParms_t", "userCmdMgr", 0x30, 8) && field("idUserCmdMgr", "cmdBuffer", 0, 1824) &&
        field("idUserCmdMgr::idUserCmdInfo", "cmd", 0, 152);
}

inline bool inputCodeMatches(const WallMemory& memory, uintptr_t base) {
    return playerCodeMatches(memory, base + 0x16cdfe0, 48, 0x7dec079c3352b789ull) &&
        playerCodeMatches(memory, base + 0x1740f70, 127, 0x42fe35190dc27154ull) &&
        playerCodeMatches(memory, base + 0x1719800, 932, 0x4207112232f50b39ull) &&
        playerCodeMatches(memory, base + 0x97f537, 162, 0xacc26d8d9e0cf082ull) &&
        playerCodeMatches(memory, base + 0x46c400, 1028, 0xa6d5571a8d0e7da8ull) &&
        playerCodeMatches(memory, base + 0xbb44d1, 31, 0xd093d53338ad680eull) &&
        playerCodeMatches(memory, base + 0x46c3f0, 12, 0x988aabf075c9d26cull) &&
        playerCodeMatches(memory, base + 0x46df60, 156, 0x0d682a75d1021aedull) &&
        playerCodeMatches(memory, base + 0x46c5b1, 40, 0xefc260bce8d23f70ull) &&
        playerCodeMatches(memory, base + 0xbb55a1, 121, 0xfd1d720fa14206fcull) &&
        playerCodeMatches(memory, base + 0x164edd0, 65, 0x4a4249c25f6313d5ull);
}

// The processed tracker is the action the player actually saw in this
// simulation step. A newly generated command may belong to a different step.
struct InputFrame {
    uintptr_t controller = 0, buffer = 0;
    InputSample processed, generated, raw;
    bool read(const WallMemory& memory, uintptr_t base, const PlayerLifetime& life) {
        auto same = [&](uintptr_t address, auto expected) {
            decltype(expected) actual{};
            return memory.get(address, actual) && actual == expected;
        };
        auto command = [&](uintptr_t address, InputSample& sample) {
            return memory.read(address, &sample, 27) && same(address, sample.tick) &&
                same(address + 16, sample.buttons);
        };
        const auto map = life.level.map;
        const auto player = life.player;
        uint32_t token = 0;
        // Only local player zero in the retail 1.1 campaign. No bot,
        // fallback controller, remote player's cmd or saved process address.
        return map && player && same(base + 0x6128718, map) && same(player + 0x10, 0) &&
            memory.get(map + 0x128b58, controller) && controller && same(controller, base + 0x2989240) &&
            memory.get(controller + 8, token) && token && same(controller + 12, token) &&
            same(controller + 16, player) && memory.get(map + 0xb11f0, buffer) && buffer == base + 0x6042210 &&
            same(base + 0x6042af8, buffer) && command(controller + 0x4188, processed) &&
            command(controller + 0x8b78, raw) && command(buffer, generated) &&
            same(map + 0x128b58, controller) && same(controller + 16, player);
    }
    std::optional<HeldActions> capture() const {
        if (!processed.playable() || !raw.playable() || raw.tick != processed.tick) return {};
        return HeldActions{processed.held().buttons & raw.held().buttons};
    }
    std::string timing(int64_t now) const {
        std::ostringstream line;
        line << "game=" << now;
        auto sample = [&](const char* kind, const InputSample& command) {
            line << " " << kind << "=" << command.tick << "/" << command.held().describe()
                << "/" << int(command.forward) << "/" << int(command.inhibited);
        };
        sample("player", processed);
        sample("raw", raw);
        sample("next", generated);
        return line.str();
    }
};
}
