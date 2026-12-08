#pragma once

#include "entity_identity.h"
#include "level_identity.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

struct AiFreezeObservation {
    uintptr_t volatileAddress = 0, controller = 0, controllerVtable = 0, fsmAddress = 0;
    int icy = 0, microwave = 0, sacrifice = 0, bfg = 0;
    bool alive = false;
    bool frozen = false;
    uintptr_t blackboard = 0;
    bool forced = false, scriptFrozen = false;
    bool otherFreeze() const { return scriptFrozen || icy != 0 || microwave != 0 || sacrifice != 0 || bfg != 0; }
    bool clear() const { return !frozen && !forced && !otherFreeze(); }
};

struct AiFreezeOperations {
    std::function<std::optional<AiFreezeObservation>(const EntityReference&)> read;
    std::function<bool(const EntityReference&)> freeze;
    std::function<bool(const EntityReference&, const AiFreezeObservation&)> thaw;
};

// Owns one requested engine freeze, never an arbitrary remembered actor pointer.
// Engine calls are supplied by the game-thread adapter; no worker owns mutation.
class AiFreezeSession {
    enum class Phase { Empty, PendingFreeze, Frozen, PendingThaw, ThawUnverified };
    Phase phase = Phase::Empty;
    LevelIdentity level;
    EntityReference target;
    AiFreezeObservation original;
    bool restoreRequested = false;
    uint64_t requestedAt = 0;
    std::string detail = "No LAB Plus frozen target.";
    bool freezeAttempted = false;
    bool observationUnavailable = false;
    bool cancelAttempted = false, freezeSeen = false;

    void clear(const char* reason) {
        phase = Phase::Empty;
        level = {};
        target = {};
        original = {};
        restoreRequested = false;
        observationUnavailable = false;
        cancelAttempted = freezeSeen = false;
        detail = reason;
    }
public:
    bool ownsTarget() const { return phase != Phase::Empty; }
    const std::string& status() const { return detail; }
    const EntityReference& ownedTarget() const { return target; }
    bool attemptedFreeze() const { return freezeAttempted; }
    bool observedFreeze() const { return freezeSeen; }
    bool restoring() const { return restoreRequested; }
    bool refreshReference(const EntityReference& current) {
        if (!ownsTarget() || current.address != target.address || current.map != target.map ||
            current.id != target.id || current.generation != target.generation || current.className != target.className) return false;
        target.slot = current.slot;
        return true;
    }
    bool unverified() const { return observationUnavailable || (cancelAttempted && !freezeSeen) || phase == Phase::ThawUnverified || detail.find("not observed") != std::string::npos; }

    std::string request(bool freezeRequested, const LevelIdentity& current, const EntityReference& aimed,
        uint64_t now, const AiFreezeOperations& operations) {
        freezeAttempted = false;
        if (!freezeRequested) {
            if (!ownsTarget()) return detail = "No LAB Plus frozen target to thaw.";
            restoreRequested = true;
            poll(current, now, true, operations);
            return detail;
        }
        if (ownsTarget()) return detail = "A LAB Plus target is already tracked; use labplus_ai_freeze 0 first.";
        if (!current || !aimed || aimed.map != current.map)
            return detail = "Aim at a living hostile AI, then run labplus_ai_freeze 1.";
        auto observed = operations.read(aimed);
        if (!observed || !observed->alive || !observed->volatileAddress || !observed->controller || !observed->controllerVtable || !observed->fsmAddress || !observed->blackboard)
            return detail = "Target identity or engine freeze state unavailable; no change.";
        if (!observed->clear()) return detail = "Target is already freezing/frozen/thawing; no change or ownership taken.";
        freezeAttempted = true;
        if (!operations.freeze(aimed)) return detail = "Engine rejected freeze (target may be ineligible); no ownership taken.";
        level = current;
        target = aimed;
        original = *observed;
        phase = Phase::PendingFreeze;
        restoreRequested = false;
        requestedAt = now;
        return detail = "Engine endless freeze requested for aimed AI; waiting for observed freeze.";
    }

    void poll(const LevelIdentity& current, uint64_t now, bool companionAvailable, const AiFreezeOperations& operations) {
        if (!ownsTarget()) return;
        if (current != level) {
            clear("Map/world changed; old target discarded without dereferencing it.");
            return;
        }
        if (!companionAvailable) restoreRequested = true;
        auto observed = operations.read(target);
        if (!observed) {
            observationUnavailable = true;
            detail = "Target temporarily unavailable; ownership retained, no mutation.";
            return;
        }
        observationUnavailable = false;
        if (!observed->alive || observed->volatileAddress != original.volatileAddress ||
            observed->controller != original.controller || observed->controllerVtable != original.controllerVtable || observed->fsmAddress != original.fsmAddress || observed->blackboard != original.blackboard) {
            clear("Target removed, dead, reused or controller changed; old target discarded without thaw.");
            return;
        }
        if (observed->otherFreeze()) {
            detail = "Another freeze type is active; automatic thaw withheld.";
            return;
        }
        if (phase == Phase::PendingFreeze) {
            if (observed->frozen) {
                freezeSeen = true;
                phase = Phase::Frozen;
                detail = "Observed engine freeze on LAB Plus target. Use labplus_ai_freeze 0 to thaw it.";
            } else {
                if (restoreRequested && !cancelAttempted && observed->forced) {
                    cancelAttempted = true;
                    operations.thaw(target, *observed);
                    detail = "Owned frozen flag restore requested before activation; retaining identity until freeze exit is observed.";
                }
                if (now >= requestedAt && now - requestedAt >= 5000)
                    detail = "Engine freeze not observed yet; target remains tracked, no success claimed.";
                return;
            }
        }
        if ((phase == Phase::PendingThaw || phase == Phase::ThawUnverified) && !observed->frozen && !observed->forced) {
            clear("Observed thaw; LAB Plus target released.");
            return;
        }
        if (phase == Phase::Frozen && !observed->frozen && !observed->forced) {
            clear("Target thawed externally; LAB Plus ownership cleared.");
            return;
        }
        if (phase == Phase::Frozen && restoreRequested && (observed->frozen)) {
            // A failed call is also not retried: it may have partially executed.
            bool requested = operations.thaw(target, *observed);
            phase = requested ? Phase::PendingThaw : Phase::ThawUnverified;
            requestedAt = now;
            detail = requested ? "Engine thaw requested for tracked AI; waiting for observed thaw." :
                "Engine thaw could not be confirmed; target remains tracked, no retry.";
        } else if (phase == Phase::PendingThaw && now >= requestedAt && now - requestedAt >= 5000) {
            phase = Phase::ThawUnverified;
            detail = "Engine thaw not observed; target remains tracked, no retry.";
        }
    }
};

enum class AiFreezeAdmission { Skipped, Requested, Rejected, Limited };

// Global admission and per-actor restoration share one current-map owner. The
// adapter supplies bounded actor batches; this owner performs no discovery/I/O.
class GlobalAiFreezeSession {
    LevelIdentity level;
    bool enabled = false;
    std::vector<AiFreezeSession> actors;
    std::unordered_set<uint64_t> owned, rejected;
    size_t pollCursor = 0;
    bool limited = false;
    std::string detail = "Global AI freeze OFF.";
    static uint64_t key(const EntityReference& target) { return (uint64_t(target.id) << 32) | target.generation; }
public:
    bool active() const { return enabled; }
    bool tracking() const { return !actors.empty(); }
    size_t trackedCount() const { return actors.size(); }
    size_t rejectedCount() const { return rejected.size(); }
    std::string status() const {
        size_t observed = 0, restoring = 0, unverified = 0;
        for (const auto& actor : actors) {
            if (actor.observedFreeze()) ++observed;
            if (actor.restoring()) ++restoring;
            if (actor.unverified()) ++unverified;
        }
        return std::string("Global AI freeze ") + (enabled ? "ON" : "OFF") + "; tracked=" + std::to_string(actors.size()) +
            "; observed=" + std::to_string(observed) + "; pending=" + std::to_string(actors.size() - observed) +
            "; restoring=" + std::to_string(restoring) + "; unverified=" + std::to_string(unverified) +
            "; engine-rejected=" + std::to_string(rejected.size()) + (limited ? "; target limit reached. " : ". ") + detail;
    }
    std::string request(bool value, const LevelIdentity& current) {
        if (!value) {
            enabled = false;
            detail = actors.empty() ? "No owned actors to thaw." : "Restoring only LAB-owned actors on game callbacks; waiting for observed thaw.";
            return status();
        }
        if (!current) { detail = "Load a playable map before enabling."; return status(); }
        if (enabled) return status();
        if (!actors.empty()) { detail = "Previous actors are still tracked/restoring; wait before enabling again."; return status(); }
        level = current;
        rejected.clear(); owned.clear(); limited = false; pollCursor = 0;
        enabled = true;
        detail = "Scanning living hostile AI, including new spawns. Engine freeze-action eligibility apply; no success until observed.";
        return status();
    }
    AiFreezeAdmission consider(const EntityReference& target, uint64_t now, const AiFreezeOperations& operations, bool eligible = true) {
        if (!target || target.map != level.map) return AiFreezeAdmission::Skipped;
        if (owned.count(key(target))) {
            // A resized map list may relocate the slot while preserving actor
            // identity. Refresh only from a freshly validated scan observation.
            if (operations.read(target)) {
                for (auto& actor : actors) if (actor.refreshReference(target)) break;
            }
            return AiFreezeAdmission::Skipped;
        }
        if (!enabled || !eligible || rejected.count(key(target)))
            return AiFreezeAdmission::Skipped;
        if (actors.size() >= 1024 || rejected.size() >= 4096) { limited = true; return AiFreezeAdmission::Limited; }
        AiFreezeSession actor;
        actor.request(true, level, target, now, operations);
        if (actor.ownsTarget()) {
            owned.insert(key(target)); actors.push_back(std::move(actor)); return AiFreezeAdmission::Requested;
        }
        if (actor.attemptedFreeze()) { rejected.insert(key(target)); return AiFreezeAdmission::Rejected; }
        return AiFreezeAdmission::Skipped; // Pre-existing freezes remain unowned, and may become eligible after natural thaw.
    }
    void poll(const LevelIdentity& current, uint64_t now, bool companionAvailable,
        const AiFreezeOperations& operations, size_t budget = 32) {
        if (!enabled && actors.empty()) return;
        if (current != level) {
            enabled = false; actors.clear(); owned.clear(); rejected.clear(); pollCursor = 0; limited = false;
            level = {};
            detail = "Map/world/loading changed: switched OFF and discarded old identities without dereferencing them.";
            return;
        }
        if (!companionAvailable && enabled) {
            enabled = false;
            detail = "Companion unavailable; restoring owned actors only while game callbacks continue.";
        }
        budget = std::min(budget, actors.size());
        for (size_t i = 0; i < budget && !actors.empty(); ++i) {
            if (pollCursor >= actors.size()) pollCursor = 0;
            auto& actor = actors[pollCursor];
            actor.poll(current, now, enabled && companionAvailable, operations);
            if (!actor.ownsTarget()) {
                // clear() erased the reference; rebuild keys after a retired actor.
                actors.erase(actors.begin() + pollCursor);
                owned.clear();
                for (const auto& retained : actors) owned.insert(key(retained.ownedTarget()));
            } else ++pollCursor;
        }
    }
};
