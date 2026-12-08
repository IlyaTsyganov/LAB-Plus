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

// Two coherent samples of the actual scaled gameplay clock, never wall time.
class AiFreezeGameClockGate {
    LevelIdentity level;
    std::optional<int64_t> previous;
public:
    bool observe(const LevelIdentity& current, std::optional<int64_t> ticks) {
        const bool advancing = current && current == level && previous && ticks && *ticks > *previous;
        level = current; previous = current ? ticks : std::nullopt;
        return advancing;
    }
};

struct AiFreezeObservation {
    uintptr_t volatileAddress = 0, controller = 0, controllerVtable = 0, fsmAddress = 0;
    int icy = 0, microwave = 0, sacrifice = 0, bfg = 0;
    bool alive = false, frozen = false; // Native scriptFrozen, not an authored FSM action.
    uintptr_t blackboard = 0;
    bool forced = false, genericFrozen = false;
    int64_t animationPauseTime = -1, duration = 0;
    float damageScale = 1.0f;
    int freezeFx = 221;
    uintptr_t physicsVtable = 0, physicsWorld = 0;
    uint32_t physicsBodyId = 0;
    uintptr_t boundFrozen = 0, boundOverride = 0;
    bool otherFreeze() const { return forced || genericFrozen || icy != 0 || microwave != 0 || sacrifice != 0 || bfg != 0; }
    bool clear() const { return !frozen && !otherFreeze(); }
    bool paused() const { return animationPauseTime >= 0; }
    bool ready() const { return clear() && !paused() && duration == 0 && damageScale == 1.0f && freezeFx == 221 && !boundFrozen && !boundOverride; }
    bool ownParameters() const { return duration == 0 && damageScale == 1.0f && freezeFx == 221 && !boundFrozen && !boundOverride; }
    bool effectObserved() const { return frozen && animationPauseTime >= 0; }
    bool sameIdentity(const AiFreezeObservation& other) const {
        return volatileAddress == other.volatileAddress && controller == other.controller && controllerVtable == other.controllerVtable &&
            fsmAddress == other.fsmAddress && blackboard == other.blackboard && physicsVtable == other.physicsVtable &&
            physicsWorld == other.physicsWorld && physicsBodyId == other.physicsBodyId;
    }
};

struct AiFreezeOperations {
    std::function<std::optional<AiFreezeObservation>(const EntityReference&)> read;
    std::function<bool(const EntityReference&)> freeze; // Delivery only; native API returns void.
    std::function<bool(const EntityReference&, const AiFreezeObservation&)> thaw; // false guarantees no engine call; safe to retry.
    std::function<bool()> mutationsAllowed; // Verified gameplay clock advancing; absent in pure fixtures.
    bool canMutate() const { return !mutationsAllowed || mutationsAllowed(); }
};

// Owns only a native script freeze started from a clear, unpaused actor. Console
// callbacks merely queue requests; the game-frame adapter owns all engine calls.
class AiFreezeSession {
    enum class Phase { Empty, PendingFreeze, Frozen, PendingThaw, ThawUnverified };
    Phase phase = Phase::Empty;
    LevelIdentity level;
    EntityReference target;
    AiFreezeObservation original;
    bool restoreRequested = false, freezeAttempted = false, freezeSeen = false, effectPresent = false;
    bool observationUnavailable = false, deferredPause = false;
    uint64_t requestedAt = 0;
    std::string detail = "No LAB Plus frozen target.";
    void clear(const char* reason) {
        phase = Phase::Empty; level = {}; target = {}; original = {};
        restoreRequested = observationUnavailable = freezeSeen = effectPresent = false;
        detail = reason;
    }
public:
    bool ownsTarget() const { return phase != Phase::Empty; }
    const std::string& status() const { return detail; }
    const EntityReference& ownedTarget() const { return target; }
    bool attemptedFreeze() const { return freezeAttempted; }
    bool observedFreeze() const { return effectPresent; }
    bool restoring() const { return restoreRequested; }
    bool waitingForUnpaused() const { return deferredPause; }
    bool unverified() const { return observationUnavailable || phase == Phase::ThawUnverified || detail.find("not observed") != std::string::npos; }
    bool refreshReference(const EntityReference& current) {
        if (!ownsTarget() || current.address != target.address || current.map != target.map || current.id != target.id ||
            current.generation != target.generation || current.className != target.className) return false;
        target.slot = current.slot; return true;
    }
    std::string request(bool freezeRequested, const LevelIdentity& current, const EntityReference& actor,
        uint64_t now, const AiFreezeOperations& operations) {
        freezeAttempted = deferredPause = false;
        if (!freezeRequested) {
            if (!ownsTarget()) return detail = "No LAB Plus frozen target to thaw.";
            restoreRequested = true; poll(current, now, true, operations); return detail;
        }
        if (ownsTarget()) return detail = "AI identity already tracked.";
        if (!current || !actor || actor.map != current.map) return detail = "Playable current-map AI required.";
        auto observed = operations.read(actor);
        if (!observed || !observed->alive || !observed->volatileAddress || !observed->controller || !observed->controllerVtable ||
            !observed->fsmAddress || !observed->blackboard || !observed->physicsVtable || !observed->physicsWorld)
            return detail = "AI identity or native state unavailable; no change.";
        if (!observed->clear()) return detail = "Pre-existing freeze remains unowned.";
        if (observed->paused() || !operations.canMutate()) {
            deferredPause = true; return detail = "Waiting for unpaused AI/gameplay; admission will be retried.";
        }
        if (!observed->ready()) return detail = "Pre-existing native timer/binding/damage/FX state remains unowned.";
        freezeAttempted = true;
        if (!operations.freeze(actor)) return detail = "Native freeze not delivered; safe state/pause guards will be retried.";
        level = current; target = actor; original = *observed;
        phase = Phase::PendingFreeze; restoreRequested = false; requestedAt = now;
        return detail = "Native script freeze requested; waiting for observed script/animation pause.";
    }
    void poll(const LevelIdentity& current, uint64_t now, bool companionAvailable, const AiFreezeOperations& operations) {
        if (!ownsTarget()) return;
        if (current != level) { clear("Map/world changed; discarded old identity without dereferencing it."); return; }
        if (!companionAvailable) restoreRequested = true;
        auto observed = operations.read(target);
        if (!observed) { effectPresent = false; observationUnavailable = true; detail = "AI temporarily unavailable; ownership retained, no mutation."; return; }
        observationUnavailable = false; effectPresent = observed->effectObserved();
        if (!observed->alive || !observed->sameIdentity(original)) {
            clear("AI removed, dead, reused or native identity changed; no thaw."); return;
        }
        if (!observed->frozen) {
            if (observed->paused() || !operations.canMutate()) {
                observationUnavailable = true;
                detail = "Script flag OFF but animation/gameplay still paused; ownership retained, no complete thaw claimed.";
                return;
            }
            // Unlike ai_forceFreeze's queued authored action, this API writes
            // scriptFrozen synchronously and never queues a later FSM freeze.
            if (freezeSeen || restoreRequested || phase == Phase::PendingThaw || phase == Phase::ThawUnverified)
                clear("Observed script/animation thaw; LAB Plus ownership released.");
            else if (now >= requestedAt && now - requestedAt >= 5000)
                detail = "Native script freeze not observed; no success claimed.";
            return;
        }
        if (observed->otherFreeze() || !observed->ownParameters()) {
            effectPresent = false; observationUnavailable = true;
            detail = "External freeze/native parameters changed; thaw withheld."; return;
        }
        if (phase == Phase::PendingFreeze && observed->effectObserved()) {
            freezeSeen = true; phase = Phase::Frozen;
            detail = "Observed native script/animation freeze.";
        } else if (phase == Phase::PendingFreeze && now >= requestedAt && now - requestedAt >= 5000)
            detail = "Complete native freeze not observed; identity remains tracked.";
        if (phase == Phase::Frozen && !effectPresent) {
            observationUnavailable = true;
            detail = "Script freeze active but animation pause not observed; ownership retained, no automatic re-freeze.";
        }
        // A menu may independently change the animation pause timestamp. It is
        // diagnostic evidence, not an invented exclusive ownership token.
        if (restoreRequested && (phase == Phase::PendingFreeze || phase == Phase::Frozen)) {
            if (!operations.canMutate()) { detail = "Restore queued; waiting for advancing gameplay clock."; return; }
            bool delivered = operations.thaw(target, *observed);
            if (delivered) { phase = Phase::PendingThaw; requestedAt = now; }
            detail = delivered ? "Native script thaw requested; waiting for observed OFF." :
                "Native thaw not delivered; safe state/pause guards will be retried.";
        } else if (phase == Phase::PendingThaw && now >= requestedAt && now - requestedAt >= 5000) {
            phase = Phase::ThawUnverified; detail = "Native thaw not observed; ownership retained, no retry.";
        }
    }
};

enum class AiFreezeAdmission { Skipped, Requested, Deferred, Limited };

// Global admission and per-actor restoration share one current-map owner. The
// adapter supplies bounded actor batches; this owner performs no discovery/I/O.
class GlobalAiFreezeSession {
    LevelIdentity level;
    bool enabled = false;
    std::vector<AiFreezeSession> actors;
    std::unordered_set<uint64_t> owned, deferred, paused;
    size_t pollCursor = 0;
    bool limited = false;
    std::string detail = "Global AI freeze OFF.";
    static uint64_t key(const EntityReference& target) { return (uint64_t(target.id) << 32) | target.generation; }
public:
    bool active() const { return enabled; }
    bool tracking() const { return !actors.empty(); }
    size_t trackedCount() const { return actors.size(); }
    size_t deferredCount() const { return deferred.size(); }
    std::string status() const {
        size_t observed = 0, restoring = 0, unverified = 0;
        std::string firstIssue;
        for (const auto& actor : actors) {
            if (actor.observedFreeze()) ++observed;
            if (actor.restoring()) ++restoring;
            if (actor.unverified()) ++unverified;
            if (firstIssue.empty() && (actor.unverified() || actor.restoring() || !actor.observedFreeze())) firstIssue = actor.status();
        }
        return std::string("Global AI freeze ") + (enabled ? "ON" : "OFF") + "; tracked=" + std::to_string(actors.size()) +
            "; observed=" + std::to_string(observed) + "; pending=" + std::to_string(actors.size() - observed) +
            "; restoring=" + std::to_string(restoring) + "; unverified=" + std::to_string(unverified) +
            "; waiting-paused=" + std::to_string(paused.size()) + "; not-delivered=" + std::to_string(deferred.size()) + (limited ? "; target limit reached. " : ". ") +
            (enabled && deferred.empty() ? "Scanning standard compatible hostile AI, including new spawns." : detail) +
            (paused.empty() ? "" : " Waiting for unpaused AI/gameplay; admission will be retried.") +
            (firstIssue.empty() ? "" : " Actor state: " + firstIssue);
    }
    std::string request(bool value, const LevelIdentity& current) {
        if (!value) {
            enabled = false; paused.clear(); deferred.clear();
            detail = actors.empty() ? "No owned actors to thaw." : "Restoring only LAB-owned actors on game callbacks; waiting for observed thaw.";
            return status();
        }
        if (!current) { detail = "Load a playable map before enabling."; return status(); }
        if (enabled) return status();
        if (!actors.empty()) { detail = "Previous actors are still tracked/restoring; wait before enabling again."; return status(); }
        level = current;
        deferred.clear(); owned.clear(); paused.clear(); limited = false; pollCursor = 0;
        enabled = true;
        detail = "Scanning living hostile AI, including new spawns. Native script freeze; no success until script/animation pause is observed.";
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
        if (!enabled || !eligible)
            return AiFreezeAdmission::Skipped;
        if (actors.size() >= 1024) { limited = true; return AiFreezeAdmission::Limited; }
        AiFreezeSession actor;
        actor.request(true, level, target, now, operations);
        if (actor.waitingForUnpaused()) { if (paused.size() < 4096) paused.insert(key(target)); }
        else paused.erase(key(target));
        if (actor.ownsTarget()) {
            deferred.erase(key(target));
            owned.insert(key(target)); actors.push_back(std::move(actor)); return AiFreezeAdmission::Requested;
        }
        if (actor.attemptedFreeze()) {
            // A void native API has no engine-rejected result. The adapter's
            // false means it performed NO call (e.g. pause/coherence changed).
            // Keep admission retryable; never replay a potentially partial call.
            if (deferred.size() < 4096) deferred.insert(key(target));
            detail = actor.status(); return AiFreezeAdmission::Deferred;
        }
        deferred.erase(key(target));
        return AiFreezeAdmission::Skipped; // Pre-existing freezes remain unowned, and may become eligible after natural thaw.
    }
    void poll(const LevelIdentity& current, uint64_t now, bool companionAvailable,
        const AiFreezeOperations& operations, size_t budget = 32) {
        if (!enabled && actors.empty()) return;
        if (current != level) {
            enabled = false; actors.clear(); owned.clear(); deferred.clear(); paused.clear(); pollCursor = 0; limited = false;
            level = {};
            detail = "Map/world/loading changed: switched OFF and discarded old identities without dereferencing them.";
            return;
        }
        if (!companionAvailable && enabled) {
            enabled = false; paused.clear(); deferred.clear();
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
