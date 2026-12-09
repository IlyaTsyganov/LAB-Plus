#pragma once

#include "level_identity.h"
#include <cstdint>
#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Two coherent samples of the actual scaled gameplay clock, never wall time.
class AiFreezeGameClockGate {
    LevelIdentity level;
    std::optional<int64_t> previous;
public:
    bool observe(const LevelIdentity& current, std::optional<int64_t> ticks) {
        const bool advancing = current && current == level && previous && ticks && *ticks > *previous;
        level = current;
        previous = current ? ticks : std::nullopt;
        return advancing;
    }
};

struct AiFreezeCvarValue {
    uintptr_t system = 0, variable = 0, data = 0;
    int number = -1;
    std::string text;
    bool bindingSupported = true;
    bool known() const { return system && variable && data && (number == 0 || number == 1) && text == std::to_string(number); }
    bool sameIdentity(const AiFreezeCvarValue& other) const {
        return system == other.system && variable == other.variable && data == other.data;
    }
    bool sameValue(const AiFreezeCvarValue& other) const { return number == other.number && text == other.text; }
};
struct AiFreezeCvarOperations {
    std::function<std::optional<AiFreezeCvarValue>(const char*)> read;
    // false guarantees no setter call; true means void setter delivered only.
    std::function<bool(const char*, const AiFreezeCvarValue&, const char*)> write;
};

// Owns process-global AI configuration independently of map/actor lifetimes.
// A level change requests release, never discards an outstanding global override.
class AiFreezeCvarGate {
    struct Record {
        std::string name;
        AiFreezeCvarValue original;
        bool setDelivered = false, restoreDelivered = false, released = false;
    };
    std::vector<std::string> names;
    std::vector<Record> records;
    bool desired = false, effective = false, conflict = false;
    std::string detail = "AI movement gate OFF.";

    void abort(const char* reason) {
        desired = effective = false;
        conflict = true;
        detail = reason;
    }
    bool readAll(const AiFreezeCvarOperations& operations, std::vector<AiFreezeCvarValue>& values) {
        values.clear();
        for (const auto& name : names) {
            auto value = operations.read(name.c_str());
            if (!value || !value->known() || !value->bindingSupported) {
                detail = "AI cvar value/identity unavailable; engine writes deferred.";
                return false;
            }
            values.push_back(*value);
        }
        return true;
    }
    void restore(const AiFreezeCvarOperations& operations) {
        bool pending = false;
        for (auto& record : records) {
            if (record.released || !record.setDelivered) {
                record.released = true;
                continue;
            }
            auto current = operations.read(record.name.c_str());
            if (!current || !current->known()) {
                pending = true;
                continue;
            }
            if (!current->sameIdentity(record.original) || !current->bindingSupported || current->number != 0) {
                // The original value has already returned, or another writer /
                // replacement object now owns the value. Never overwrite it.
                record.released = true;
                continue;
            }
            if (record.restoreDelivered) {
                pending = true; // An ambiguous delivered setter is never replayed.
                continue;
            }
            if (!operations.write(record.name.c_str(), *current, record.original.text.c_str())) {
                pending = true; // Proven no-call guard failure is safe to retry.
                continue;
            }
            record.restoreDelivered = true;
            auto after = operations.read(record.name.c_str());
            if (after && after->known() && (!after->sameIdentity(record.original) || after->number != 0))
                record.released = true;
            else pending = true;
        }
        if (!pending) {
            records.clear();
            detail = conflict ? "AI gate OFF after external intervention; external values preserved." : "Owned AI cvars restored; gate OFF.";
        } else detail = "AI gate release pending/unverified; retained process ownership, no ambiguous setter replay.";
    }
public:
    explicit AiFreezeCvarGate(std::vector<std::string> variables) : names(std::move(variables)) {}
    bool ready() const { return desired && effective; }
    bool requested() const { return desired; }
    bool aborted() const { return conflict; }
    bool tracking() const { return !records.empty(); }
    std::string status() const {
        std::string result = detail;
        if (records.empty()) return result + " Captured originals: none.";
        for (const auto& record : records) {
            result += " " + record.name + " original=" + record.original.text + "; ownership=";
            result += record.released ? "released" : record.restoreDelivered ? "restore-delivered" :
                record.setDelivered ? "owned-zero" : record.original.number == 0 ? "borrowed-zero" : "capture-only";
            result += ".";
        }
        return result;
    }
    void request(bool value) {
        if (!value) {
            desired = effective = false;
            detail = records.empty() ? "AI movement gate OFF." : "Restoring owned process-global AI cvars.";
        } else if (!desired && records.empty()) {
            desired = true;
            effective = false;
            conflict = false;
            detail = "Waiting to acquire AI movement gate during gameplay.";
        }
    }
    void poll(const AiFreezeCvarOperations& operations, bool acquisitionAllowed) {
        effective = false;
        if (!desired) {
            if (!records.empty()) restore(operations);
            return;
        }
        if (records.empty()) {
            if (!acquisitionAllowed) {
                detail = "AI gate acquisition deferred until unpaused gameplay.";
                return;
            }
            std::vector<AiFreezeCvarValue> values;
            if (!readAll(operations, values)) return;
            // Capture ALL originals before the first setter in a group.
            for (size_t i = 0; i < names.size(); ++i) records.push_back({names[i], values[i]});
        }
        for (auto& record : records) {
            auto current = operations.read(record.name.c_str());
            if (!current || !current->known()) {
                detail = "AI gate observation unavailable; combined freeze unverified.";
                return;
            }
            if (!current->sameIdentity(record.original) || !current->bindingSupported) {
                record.released = true;
                abort("AI cvar identity changed; stopped admission and preserving foreign object.");
                restore(operations);
                return;
            }
            const int expected = record.setDelivered ? 0 : record.original.number;
            if (current->number != expected || (!record.setDelivered && !current->sameValue(record.original))) {
                record.released = true;
                abort("AI cvar changed externally; stopped admission and restoring remaining owned values.");
                restore(operations);
                return;
            }
            if (current->number == 0) continue; // Pre-existing zero is borrowed, never restored to one.
            if (!acquisitionAllowed) {
                detail = "AI gate acquisition deferred until unpaused gameplay.";
                return;
            }
            if (!operations.write(record.name.c_str(), *current, "0")) {
                detail = "AI gate setter not delivered; safe guards will be retried.";
                return;
            }
            record.setDelivered = true;
            auto after = operations.read(record.name.c_str());
            if (!after || !after->known()) {
                detail = "AI gate setter delivered but result unavailable; ownership retained, no replay.";
                return;
            }
            if (!after->sameIdentity(record.original) || !after->bindingSupported || after->number != 0) {
                record.released = true;
                abort("AI gate update not observed or overridden; rolling back other owned values.");
                restore(operations);
                return;
            }
        }
        effective = true;
        detail = "Observed ai_enable=0 and ai_enablePhysics=0; process-global gates held until release.";
    }
};
