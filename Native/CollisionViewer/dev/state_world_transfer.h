#pragma once

#include "../src/player_state_world.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <type_traits>
#include <utility>

namespace devStates {
// Scratch data for one handoff only. A hole has zero type and no detail.
// Address each row by map index so despawning an entity never shifts the
// remaining deltas. Only the named fields cross the DLL boundary.
class WorldTransfer {
    using Row = std::array<uint32_t, 17>;
    std::vector<Row> previous;

    template<size_t Width, class... T>
    static void values(bool reading, uint32_t* word, T&... fields) {
        static_assert((sizeof(T) + ...) == Width * sizeof(uint32_t));
        auto part = [&](auto& value) {
            using Value = std::remove_reference_t<decltype(value)>;
            static_assert(std::is_arithmetic_v<Value> || std::is_enum_v<Value>);
            static_assert(sizeof(value) == 4 || sizeof(value) == 8);
            if (reading) std::memcpy(&value, word, sizeof(value));
            else std::memcpy(word, &value, sizeof(value));
            word += sizeof(value) / sizeof(*word);
        };
        (part(fields), ...);
    }

    static void entity(bool reading, Row& row, player11::WorldObject& item) {
        if (!reading) item.generation ^= item.id;
        values<5>(reading, row.data(), item.type, item.id, item.generation, item.think, item.pool);
        if (reading) item.generation ^= item.id;
    }
    static void detail(bool reading, Row& row, player11::WorldDetail& d) {
        values<12>(reading, row.data() + 5, d.kind, d.origin.x, d.origin.y, d.origin.z,
            d.velocity.x, d.velocity.y, d.velocity.z, d.health, d.state, d.time, d.flags);
    }

    // At most five bytes per uint32_t. Reject overflow and overlong encodings.
    template<class Byte>
    static bool number(bool reading, Byte& byte, uint32_t& value) {
        if (reading) value = 0;
        for (unsigned shift = 0; shift <= 28; shift += 7) {
            const auto part = value >> shift;
            auto b = static_cast<uint8_t>((part & 127) | (part > 127 ? 128 : 0));
            if (!byte(b) || (shift == 28 && b > 15) || (shift && !b)) return false;
            if (reading) value |= uint32_t(b & 127) << shift;
            if (b < 128) return true;
        }
        return false;
    }

    // Scan each field as a column of differences from the previous slot.
    // A nonzero code is a signed change of difference (zigzag). Zero is
    // followed by the number of rows for which the difference stays equal.
    template<class Byte>
    bool stream(bool reading, Byte& byte, std::vector<Row>& rows) {
        for (size_t col = 0; col < Row{}.size(); ++col) {
            auto prior = [&](size_t i) { return i < previous.size() ? previous[i][col] : 0u; };
            uint32_t delta = 0;
            for (size_t i = 0; i < rows.size();) {
                uint32_t code = 0, count = 1;
                if (!reading) {
                    uint32_t change = rows[i][col] - prior(i) - delta;
                    code = (change << 1) ^ (0u - (change >> 31));
                    if (!code) {
                        while (i + count < rows.size() && rows[i + count][col] - prior(i + count) == delta) ++count;
                    }
                }
                if (!number(reading, byte, code)) return false;
                if (code) delta += (code >> 1) ^ (0u - (code & 1));
                else if (!number(reading, byte, count) || !count || count > rows.size() - i) return false;
                if (reading) {
                    for (size_t j = i; j < i + count; ++j) rows[j][col] = prior(j) + delta;
                }
                i += count;
            }
        }
        previous = std::move(rows);
        return true;
    }

public:
    template<class Byte>
    bool write(const player11::WorldFrame& frame, Byte byte) {
        if (!frame.valid()) return false;
        std::vector<Row> rows(frame.capacity);
        for (auto item : frame.entities) entity(false, rows[item.index], item);
        for (auto d : frame.details) detail(false, rows[d.index], d);
        return stream(false, byte, rows);
    }

    template<class Byte>
    bool read(player11::WorldFrame& frame, uint32_t entities, uint32_t details, Byte byte) {
        if (!frame.capacity || frame.capacity > 32768 || !entities || entities > frame.capacity ||
            details > entities) return false;
        std::vector<Row> rows(frame.capacity);
        if (!stream(true, byte, rows)) return false;
        frame.entities.reserve(entities);
        frame.details.reserve(details);
        for (uint32_t i = 0; i < frame.capacity; ++i) {
            auto& row = previous[i];
            if (!row[0]) {
                if (row != Row{}) return false;
                continue;
            }
            if (frame.entities.size() == entities) return false;
            auto& item = frame.entities.emplace_back();
            item.index = i;
            entity(true, row, item);
            if (row[5]) {
                if (frame.details.size() == details) return false;
                auto& d = frame.details.emplace_back();
                d.index = i;
                detail(true, row, d);
            } else if (std::any_of(row.begin() + 6, row.end(), [](uint32_t value) { return value != 0; })) {
                return false;
            }
        }
        return frame.entities.size() == entities && frame.details.size() == details && frame.valid();
    }
};
}
