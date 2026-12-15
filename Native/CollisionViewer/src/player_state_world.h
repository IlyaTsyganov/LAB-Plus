#pragma once

#include "scene_model.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <cstdint>
#include <string>
#include <vector>

// A same-tick inventory of the map for comparing two branches of play.
// Class RVAs and slot identities are opaque equality keys. They are never
// dereferenced. The census alone cannot recreate a destroyed object.
namespace player11 {
struct WorldObject {
    uint32_t index = 0, id = 0, generation = 0, type = 0;
    int32_t think = 0, pool = 0;

    bool sameIdentity(const WorldObject& other) const {
        return index == other.index && id == other.id && generation == other.generation && type == other.type;
    }
};

enum class WorldKind : uint32_t { Actor = 1, Encounter, Mover, Pickup, Projectile };

struct WorldDetail {
    uint32_t index = 0;
    WorldKind kind{};
    Vec3 origin{}, velocity{};
    float health = 0;
    int32_t state = 0;
    int64_t time = 0;
    uint32_t flags = 0;

    bool valid() const {
        auto bounded = [](Vec3 v) {
            return std::abs(v.x) < 1e7f && std::abs(v.y) < 1e7f && std::abs(v.z) < 1e7f;
        };
        return kind >= WorldKind::Actor && kind <= WorldKind::Projectile && bounded(origin) &&
            bounded(velocity) && std::abs(health) < 1e10f;
    }

    bool matches(const WorldDetail& other) const {
        auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
        return index == other.index && kind == other.kind && same(origin, other.origin) &&
            same(velocity, other.velocity) && health == other.health && state == other.state &&
            time == other.time && flags == other.flags;
    }
};

struct WorldFrame {
    int64_t tick = 0;
    uint32_t capacity = 0;
    std::vector<WorldObject> entities;
    std::vector<WorldDetail> details;

    bool valid() const {
        if (tick < 0 || !capacity || capacity > 32768 || entities.empty() ||
            entities.size() > capacity || details.size() > entities.size()) return false;
        size_t detail = 0;
        uint32_t next = 0;
        for (const auto& item : entities) {
            if (item.index < next || item.index >= capacity || !item.type) return false;
            next = item.index + 1;
            if (detail < details.size() && details[detail].index == item.index) {
                if (!details[detail++].valid()) return false;
            }
        }
        return detail == details.size();
    }

    std::string describe() const {
        size_t count[6]{};
        for (const auto& d : details) {
            if (d.kind >= WorldKind::Actor && d.kind <= WorldKind::Projectile) ++count[unsigned(d.kind)];
        }
        return "tick=" + std::to_string(tick) + " entities=" + std::to_string(entities.size()) +
            " AI=" + std::to_string(count[1]) + " encounters=" + std::to_string(count[2]) +
            " movers=" + std::to_string(count[3]) + " props=" + std::to_string(count[4]) +
            " projectiles=" + std::to_string(count[5]);
    }
};

inline const WorldObject* worldObject(const WorldFrame& frame, uint32_t index) {
    auto it = std::lower_bound(frame.entities.begin(), frame.entities.end(), index,
        [](const WorldObject& item, uint32_t key) { return item.index < key; });
    return it != frame.entities.end() && it->index == index ? &*it : nullptr;
}

// A sync can append and then remove several temporary entities. The
// compacted table can put a living participant at a different index.
// Matching by ID alone is insufficient even when the new row is unique.
class WorldRows {
    std::unordered_map<uint32_t, const WorldObject*> rows;

public:
    explicit WorldRows(const WorldFrame& frame) {
        rows.reserve(frame.entities.size());
        for (const auto& item : frame.entities) {
            if (!item.id) continue;
            const auto [it, unique] = rows.emplace(item.id, &item);
            if (!unique) it->second = nullptr;
        }
    }

    bool contains(uint32_t id) const { return rows.find(id) != rows.end(); }

    const WorldObject* find(const WorldObject& wanted) const {
        const auto it = rows.find(wanted.id);
        if (it == rows.end()) return nullptr;
        const auto* row = it->second;
        if (!row || row->generation != wanted.generation || row->type != wanted.type ||
            row->pool != wanted.pool) return nullptr;
        return row;
    }
};

struct WorldDifference {
    size_t missing = 0, added = 0, replaced = 0, activity = 0, changed = 0;
    std::string describe() const {
        return "missing=" + std::to_string(missing) + " added=" + std::to_string(added) +
            " replaced=" + std::to_string(replaced) + " activity=" + std::to_string(activity) +
            " detail=" + std::to_string(changed);
    }
};

// Merge the two ordered tables. A reused slot counts as a replacement even
// when both objects have identical coordinates and health.
inline WorldDifference compareWorld(const WorldFrame& saved, const WorldFrame& now) {
    WorldDifference diff;
    size_t a = 0, b = 0, left = 0, right = 0;
    auto detailAt = [](const WorldFrame& frame, size_t& cursor, uint32_t index) -> const WorldDetail* {
        while (cursor < frame.details.size() && frame.details[cursor].index < index) ++cursor;
        return cursor < frame.details.size() && frame.details[cursor].index == index ? &frame.details[cursor] : nullptr;
    };
    while (a < saved.entities.size() && b < now.entities.size()) {
        const auto& x = saved.entities[a];
        const auto& y = now.entities[b];
        if (x.index < y.index) { ++diff.missing; ++a; continue; }
        if (x.index > y.index) { ++diff.added; ++b; continue; }
        if (!x.sameIdentity(y)) ++diff.replaced;
        else {
            if (x.think != y.think || x.pool != y.pool) ++diff.activity;
            const auto* l = detailAt(saved, left, x.index);
            const auto* r = detailAt(now, right, y.index);
            if (bool(l) != bool(r) || (l && !l->matches(*r))) ++diff.changed;
        }
        ++a;
        ++b;
    }
    diff.missing += saved.entities.size() - a;
    diff.added += now.entities.size() - b;
    return diff;
}
}
