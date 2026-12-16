#pragma once

#include "level_identity.h"
#include "player_state_abilities.h"
#include "player_state_deadlines.h"
#include "player_state_phase.h"
#include "player_state_traversal.h"
#include "player_state_sync_frame.h"
#include "player_state_quick.h"
#include "player_state_world.h"
#include "player_state_events.h"
#include "player_state_input.h"
#if defined(LABPLUS_STATE_MODULE)
#include "player_state_action_event.h"
#include "player_state_actor_motion.h"
#include "player_state_idle_check.h"
#include "player_state_population.h"
#include "player_state_sync_wait.h"
#endif
#include "scene_model.h"
#include "game_timer_model.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace player11 { class RepeatedPhase; }

enum class PlayerAction { Save, Load, Status };
struct PlayerRequest {
    PlayerAction action;
    unsigned slot;
};

inline bool isPlayerStateAction(const std::string& name) {
    return name == "labplus_state_save" || name == "labplus_state_load" || name == "labplus_state_status";
}

inline unsigned parsePlayerSlot(const std::string& text) {
    if (text == "10") return 10;
    if (text.size() == 1 && text[0] >= '1' && text[0] <= '9') return unsigned(text[0] - '0');
    return 0;
}

// A transient navigation action. Numbered binds ignore the selection. Resolve
// the active slot before enqueueing so a later selection cannot retarget a save.
inline unsigned selectedPlayerSlot(const std::string& text, unsigned active) {
    if (text == "next") return active == 10 ? 1 : active + 1;
    if (text == "prev") return active == 1 ? 10 : active - 1;
    return parsePlayerSlot(text);
}

inline std::optional<PlayerRequest> parsePlayerStateAction(const std::vector<std::string>& args, unsigned active = 1) {
    if (args.empty() || !isPlayerStateAction(args[0])) return {};
    if (args[0] == "labplus_state_status") {
        if (args.size() == 1) return PlayerRequest{PlayerAction::Status, 0};
        return {};
    }
    if (args.size() != 2) return {};
    const unsigned slot = args[1] == "active" ? active : parsePlayerSlot(args[1]);
    if (slot < 1 || slot > 10) return {};
    return PlayerRequest{args[0] == "labplus_state_save" ? PlayerAction::Save : PlayerAction::Load, slot};
}

// Addresses are equality guards for a single live world. They never supply a write destination.
struct PlayerLifetime {
    LevelIdentity level;
    uintptr_t player = 0, record = 0;
    uint32_t user = 0, id = 0, generation = 0;
    int respawns = 0;
    int64_t spawned = 0;
    std::string campaignSlot;

    bool operator==(const PlayerLifetime& other) const {
        return level == other.level && player == other.player && record == other.record &&
            user == other.user && campaignSlot == other.campaignSlot && id == other.id &&
            generation == other.generation && respawns == other.respawns && spawned == other.spawned;
    }
};

struct EquipmentState {
    bool owned = false;
    int charges = 0;
    int64_t start = 0, duration = 0, recharge = 0, reuse = 0;
};

struct AmmoState {
    std::string pool;
    uint32_t token = 0;
    int capacity = 0, extra = 0, count = 0;

    bool samePool(const AmmoState& other) const {
        return pool == other.pool && token == other.token && capacity == other.capacity && extra == other.extra;
    }

    bool valid() const {
        return !pool.empty() && pool.size() <= 96 && pool != "fist" &&
            pool.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_") == std::string::npos &&
            capacity > 0 && capacity <= 10000 && extra >= 0 && extra <= 10000 &&
            count >= 0 && count <= capacity + extra;
    }
};

// Position used by player physics when the player walks off a ledge.
// Older development slots have jump counters but no support sample.
struct JumpSupport {
    Vec3 lastOnGround{};
    uint8_t groundPlane = 0;
};

struct PlayerState {
    PlayerLifetime life;
    int64_t tick = 0;
    Vec3 origin{}, angles{}, velocity{}, nonPushed{};
    Vec3 relativeVelocity{}, acceleration{}, previousVelocity{}, previousRelative{}, previousNonPushed{}, playerPrevious{};
    int jumps = 0, usedJump = 0, usedDouble = 0, extra = 0, shape = 0;
    uint8_t needsRelease = 0;
    std::optional<JumpSupport> support;
    int64_t lastJump = 0, lastDouble = 0, lastGround = 0;
    float health = 0, armor = 0, maxHealth = 0, maxArmor = 0;
    int64_t launcher = 0, flame = 0;
    std::array<EquipmentState, 3> equipment{};
    std::vector<AmmoState> ammo;
    std::optional<PlayerAbilities> abilities;
    std::optional<player11::HandPhase> handPhase;
    std::optional<player11::WeaponSelection> selection;
    std::optional<player11::BladeCharge> blade;
    std::shared_ptr<const player11::WorldFrame> world;
    std::vector<player11::ActorAnimation> actorAnimations;
    std::optional<player11::EventQueue> events;
    std::optional<player11::HeldActions> held;
    std::optional<player11::ActionDeadlines> actionDeadlines;
    std::optional<player11::ModuleAction> moduleAction;
    std::optional<player11::QuickAction> quickAction;
    std::optional<player11::TemporaryPose> temporaryPose;
    bool continuingAttack = false;
    std::optional<player11::GraphTail> graphTail;
    std::optional<player11::LoopPrefix> loopPrefix;
    std::optional<player11::SyncFrame> sync;
    std::optional<player11::traversal::Frame> traversal;

    bool compatible(const PlayerState& current) const {
        if (sync || current.sync || !(life == current.life) || tick > current.tick || shape != current.shape ||
            maxHealth != current.maxHealth || maxArmor != current.maxArmor) return false;
        if (abilities && (!current.abilities || !abilities->compatible(*current.abilities))) return false;
        if (ammo.size() != current.ammo.size()) return false;
        for (size_t i = 0; i < ammo.size(); ++i) {
            if (!ammo[i].samePool(current.ammo[i])) return false;
        }
        for (size_t i = 0; i < equipment.size(); ++i) {
            if (equipment[i].owned != current.equipment[i].owned) return false;
        }
        return true;
    }

    // Ordinary and paired-scene slots share the same world data contract.
    // Rebasing an ordinary player's clocks need not rebase its world.
    bool validWorldPayload() const {
        if (world && (world->tick > tick || !world->valid())) return false;
        if (events && (!world || !events->valid(*world))) return false;
        if (actorAnimations.size() > player11::ActorAnimation::limit) return false;
        size_t detail = 0;
        for (const auto& animation : actorAnimations) {
            if (!world || !animation.valid(world->tick)) return false;
            while (detail < world->details.size() && world->details[detail].index < animation.index) ++detail;
            if (detail == world->details.size() || world->details[detail].index != animation.index ||
                world->details[detail].kind != player11::WorldKind::Actor || world->details[detail].health <= 0)
                return false;
            ++detail;
        }
        return !sync || !world || world->tick == tick;
    }

    bool valid() const {
        constexpr int64_t hour = 3600LL * int64_t(gameTimerTicksPerSecond);
        if (!validWorldPayload()) return false;
        if (traversal && (sync || !traversal->valid(tick) ||
            (traversal->approach && !traversal->accepts(*traversal->approach, tick, origin)))) return false;
        if (sync) {
            const auto& player = sync->scene.player;
            return life.level && life.player && life.record && !life.campaignSlot.empty() &&
                tick >= 0 && tick <= hour * 24 * 365 && sync->scene.tick == tick &&
                player.entity.id == life.id && player.entity.generation == life.generation &&
                sync->valid() && ammo.empty() && !abilities &&
                !support && !handPhase && !selection && !blade &&
                !held && !actionDeadlines && !moduleAction && !quickAction &&
                !temporaryPose && !continuingAttack && !graphTail && !loopPrefix;
        }
        auto bounded = [](Vec3 value, float limit) {
            return std::abs(value.x) < limit && std::abs(value.y) < limit && std::abs(value.z) < limit;
        };
        auto validTime = [&](int64_t t) { return t >= -hour && t <= tick + hour; };
        if (!life.level || !life.player || !life.record || life.campaignSlot.empty() ||
            tick < 0 || tick > hour * 24 * 365 || !bounded(origin, 1000000) || !bounded(angles, 361) ||
            std::abs(angles.z) > 180.f || !bounded(velocity, 10000) || !bounded(nonPushed, 10000) ||
            !bounded(relativeVelocity, 10000) || !bounded(acceleration, 1e7f) ||
            !bounded(previousVelocity, 10000) || !bounded(previousRelative, 10000) ||
            !bounded(previousNonPushed, 10000) || !bounded(playerPrevious, 10000) ||
            !(health > 0 && health <= maxHealth && maxHealth <= 10000 &&
              armor >= 0 && armor <= maxArmor && maxArmor <= 10000) ||
            (support && (support->groundPlane > 1 || !bounded(support->lastOnGround, 1000000))) ||
            shape < 0 || shape > 8 || needsRelease > 1 || !validTime(lastJump) || !validTime(lastDouble) ||
            !validTime(lastGround) || !validTime(launcher) || !validTime(flame)) return false;
        for (int count : {jumps, usedJump, usedDouble, extra}) {
            if (count < 0 || count > 10000) return false;
        }
        if (abilities && !abilities->valid(tick)) return false;
        if (handPhase && !handPhase->valid(tick)) return false;
        if (selection && !selection->valid()) return false;
        if (quickAction && (!quickAction->valid(tick) ||
            (selection && selection->primary != quickAction->primary) ||
            (handPhase && handPhase->held != quickAction->token && handPhase->held != quickAction->primary)))
            return false;
        if (temporaryPose && (!handPhase || !quickAction || !temporaryPose->valid(*handPhase, *quickAction)))
            return false;
        if (blade && (!handPhase || blade->token != handPhase->held || !blade->valid(handPhase->sampled)))
            return false;
        if (held && !held->valid()) return false;
        if (loopPrefix && (!continuingAttack || !moduleAction || graphTail || !loopPrefix->signature ||
            !loopPrefix->count || loopPrefix->count > 32)) return false;
        if (graphTail && (continuingAttack || !handPhase || !handPhase->route || !selection ||
            !actionDeadlines || handPhase->held != selection->primary || handPhase->held != actionDeadlines->token ||
            graphTail->previousStart < 0 || graphTail->previousStart > handPhase->start ||
            graphTail->changeId < 0 || !graphTail->models)) return false;
        if (continuingAttack && (!held || !(held->buttons & player11::HeldActions::attack) ||
            !actionDeadlines || !selection || !handPhase || handPhase->held != selection->primary))
            return false;
        if (actionDeadlines && (!handPhase || actionDeadlines->token != handPhase->held ||
            !actionDeadlines->valid(tick))) return false;
        if (moduleAction && (!handPhase || !actionDeadlines || !moduleAction->valid(handPhase->sampled)))
            return false;
        if (ammo.size() > 32) return false;
        for (size_t i = 0; i < ammo.size(); ++i) {
            if (!ammo[i].valid()) return false;
            for (size_t j = 0; j < i; ++j) {
                if (ammo[j].pool == ammo[i].pool || ammo[j].token == ammo[i].token) return false;
            }
        }
        for (const auto& item : equipment) {
            if (item.owned && (item.charges < 0 || item.charges > 16 || item.duration < 0 ||
                item.duration > hour || !validTime(item.start) || !validTime(item.recharge) ||
                !validTime(item.reuse))) return false;
        }
        return true;
    }

    // Only positive absolute game times move. Zero/negative sentinels and durations stay intact.
    PlayerState atTick(int64_t now) const {
        auto copy = *this;
        auto move = [&](int64_t& value) {
            if (value > 0) value += now - tick;
        };
        move(copy.lastJump);
        move(copy.lastDouble);
        move(copy.lastGround);
        if (copy.quickAction) copy.quickAction->rebase(move);
        move(copy.launcher);
        move(copy.flame);
        if (copy.actionDeadlines) copy.actionDeadlines->rebase(move);
        for (auto& item : copy.equipment) {
            if (!item.owned) continue;
            move(item.start);
            move(item.recharge);
            move(item.reuse);
        }
        if (copy.abilities) {
            if (copy.abilities->dash) copy.abilities->dash->rebase(move);
            if (copy.abilities->punch) move(copy.abilities->punch->lastUsed);
        }
        // The airborne approach belongs exclusively to the source timeline.
        if (copy.traversal) copy.traversal->approach.reset();
        copy.tick = now;
        return copy;
    }

    std::string resourceSummary() const {
        std::ostringstream result;
        result.imbue(std::locale::classic());
        result << "HP " << health << " armor " << armor << " v(" << std::fixed << std::setprecision(2)
            << velocity.x << "," << velocity.y << "," << velocity.z << ") jumps=" << jumps;
        if (support) result << " ground=" << unsigned(support->groundPlane)
            << " dz=" << origin.z - support->lastOnGround.z;
        for (const auto& item : ammo) {
            if (item.pool != "crucible") result << " " << item.pool << " " << item.count;
        }
        if (abilities && abilities->crucible) result << " crucible=" << int(abilities->crucible->current);
        if (abilities && abilities->crucible && abilities->crucible->active) result << "(active)";
        if (quickAction) result << " quick=" << quickAction->token << "/" << quickAction->primary
            << " next=" << quickAction->next << " return=" << quickAction->switchBack;
        constexpr const char* names[] = {"frag", "ice", "flame"};
        for (size_t i = 0; i < equipment.size(); ++i) {
            const auto& item = equipment[i];
            if (!item.owned) continue;
            const auto end = i == 2 ? std::max(item.recharge, item.reuse) : item.recharge;
            result << " " << names[i] << "=" << item.charges;
            if (end > tick) result << "/" << double(end - tick) / gameTimerTicksPerSecond << "s";
        }
        if (abilities && abilities->dash) {
            const auto& dash = *abilities->dash;
            result << " dash=" << dash.current << "/" << double(dash.remaining) / gameTimerTicksPerSecond << "s";
        }
        if (abilities && abilities->punch) result << " BP=" << abilities->punch->charge;
        return result.str();
    }

    std::string viewCommand(float height, float epsilon) const {
        std::ostringstream out;
        out.imbue(std::locale::classic());
        out << std::fixed << std::setprecision(9) << "setviewpos " << origin.x << " " << origin.y
            << " " << origin.z + (height - epsilon) << " " << angles.y << " " << angles.x;
        return out.str();
    }

    bool atPose(const PlayerState& other) const {
        auto degrees = [](float delta) { return std::abs(std::remainder(delta, 360.f)) <= .25f; };
        return std::abs(origin.x - other.origin.x) <= .02f && std::abs(origin.y - other.origin.y) <= .02f &&
            std::abs(origin.z - other.origin.z) <= .02f && degrees(angles.x - other.angles.x) &&
            degrees(angles.y - other.angles.y);
    }
};

namespace player11::traversal {
// Re-entry can finish many simulation steps after placement. Keep the
// diagnostic clock independent of the one used by inventory and input.
struct PoseWindow {
    PlaybackWindow frames;
    int64_t source = 0;
    uint64_t revision = 0;

    bool active() const { return frames.slot && frames.step < 10; }

    template<class Emit>
    void observe(int64_t tick, const char* cancelled, Emit emit) {
        if (!active()) return;
        if (!cancelled && tick < frames.last) cancelled = "clock";
        if (cancelled) {
            if (!frames.step) emit(1, cancelled);
            emit(10, cancelled);
            *this = {};
            return;
        }
        if (frames.sample(tick, false)) emit(frames.step, nullptr);
        if (frames.step == 10) *this = {};
    }
};
}

// Keep at most one follow-up load. Only the game callback owns the snapshots
// and may advance a queued request to running or retire the running request.
class PlayerStateSession {
    static constexpr uint8_t slotCount = 10;
    static constexpr uint8_t statusCode = 2 * slotCount + 1;
    static bool isLoad(uint8_t code) { return code > slotCount && code < statusCode; }
    struct Requests {
        uint8_t running = 0;
        uint8_t queued = 0;
    };
    static_assert(sizeof(Requests) == 2 && std::atomic<Requests>::is_always_lock_free);
    std::atomic<Requests> mailbox{Requests{}};
    std::array<std::optional<PlayerState>, slotCount> slots{};
    std::optional<PlayerLifetime> owner;
    std::string last = "No requests yet.";
    uint64_t deadline = 0;
    uint64_t dashDeadline = 0;
    unsigned loading = 0;
    unsigned placements = 0;
    uint64_t retryAt = 0;
    int64_t placementTick = 0;
    bool disabled = false;
    unsigned observeSlot = 0;
    int64_t observedTick = 0;
    bool refreshAmmo = false;
public:
    player11::HoldSession input;
    bool request(PlayerRequest action) {
        if (action.action != PlayerAction::Status && (action.slot < 1 || action.slot > slots.size())) return false;
        const uint8_t code = action.action == PlayerAction::Status ? statusCode :
            static_cast<uint8_t>(action.slot + (action.action == PlayerAction::Load ? slotCount : 0));
        auto state = mailbox.load();
        do {
            // Save and status are exclusive in both directions. A later load
            // can replace a queued load, never the one awaiting placement.
            if ((state.running || state.queued) && !isLoad(code)) return false;
            if (state.running && !isLoad(state.running)) return false;
            if (state.queued && !isLoad(state.queued)) return false;
        } while (!mailbox.compare_exchange_weak(state, Requests{state.running, code}));
        return true;
    }
    bool hasRequest() const {
        const auto state = mailbox.load();
        return state.running || state.queued;
    }
    bool active() const { return owner.has_value() || hasRequest(); }
    const PlayerLifetime* lifetime() const { return owner ? &*owner : nullptr; }
    void reset() {
        input = {};
        observeSlot = 0;
#if defined(LABPLUS_STATE_MODULE)
        windup = {};
        idleChecks.clear();
        bindIdle.reset();
        verifyBoundIdle.reset();
        actorTrace.begin(0, 0);
        playback = {};
        perkSwitch = {};
        inspectedInventory = false;
        approaches = {};
        traversalInputs = 0;
        resumeTraversal = {};
        traversalPose = {};
        enteringTraversal = false;
        traversalWait = {};
        checkSync = {};
        firstSync = {};
        captureIds = {};
        loadId = 0;
        loadSlot = 0;
        syncWait = {};
        population = {};
        startingSync = {};
        statusWait = statusSent = changeReturn = false;
        quickSent = false;
        pendingItem = 0;
        resumeAttack = {};
        moduleEntry = {};
        chargeEntry = {};
#endif
        slots = {};
        owner.reset();
        dashDeadline = 0;
        mailbox.store({});
        loading = 0;
        disabled = false;
        last = "Session ended.";
    }
    std::optional<PlayerRequest> take() {
        auto state = mailbox.load();
        do {
            if (state.running || !state.queued) return {};
        } while (!mailbox.compare_exchange_weak(state, Requests{state.queued, 0}));
        const auto code = state.queued;
        if (code == statusCode) return PlayerRequest{PlayerAction::Status, 0};
        if (isLoad(code)) return PlayerRequest{PlayerAction::Load, unsigned(code - slotCount)};
        return PlayerRequest{PlayerAction::Save, code};
    }
    std::string finish(const std::string& message, bool block = false) {
        last = message;
#if defined(LABPLUS_STATE_MODULE)
        statusWait = statusSent = changeReturn = false;
        quickSent = false;
        perkSwitch = {};
        firstSync = {};
        enteringTraversal = false;
        traversalWait.finishRequest();
        syncWait = {};
        population = {};
        startingSync = {};
#endif
        disabled = disabled || block;
        dashDeadline = 0;
        loading = 0;
        if (disabled) {
            input.clear("blocked");
            mailbox.store({});
        } else {
            auto state = mailbox.load();
            while (!mailbox.compare_exchange_weak(state, Requests{0, state.queued})) {}
        }
        return last;
    }
    bool blocked() const { return disabled; }
    void requestAmmoRefresh() { refreshAmmo = observeSlot != 0; }
    bool ammoRefreshPending() const { return observeSlot && refreshAmmo; }
#if defined(LABPLUS_STATE_MODULE)
    player11::ActorTrace actorTrace;
    player11::PlaybackWindow playback;
    // Diagnostic identity is local to this module. Imported slots have no
    // capture id in schemas 1-19. Never manufacture a source revision for them.
    struct {
        unsigned slot = 0;
        uint64_t operation = 0;
        int64_t tick = 0;
        std::vector<uint16_t> crossed;
        std::shared_ptr<const player11::RepeatedPhase> repeated;
    } checkSync;
    std::array<uint64_t, slotCount> captureIds{};
    uint64_t loadId = 0;
    unsigned loadSlot = 0;
    bool inspectedInventory = false;
    unsigned pendingItem = 0;
    player11::PendingHold resumeAttack;
    struct StartingSync {
        uint32_t controller = 0;
        int64_t spawned = 0;
        int request = 0;

        bool matches(const player11::SyncScene& scene, int id) const {
            return controller && controller == scene.controller.entity.id && request == id &&
                scene.controller.spawned == spawned && player11::FirstSyncTick::entering(scene);
        }
    } startingSync;
    player11::SyncWait syncWait;
    player11::population::Batch population;
    static_assert(slotCount <= player11::traversal::History::Activation::slotLimit);
    player11::traversal::History approaches;
    player11::traversal::Resume resumeTraversal;
    player11::traversal::PoseWindow traversalPose;
    unsigned traversalInputs = 0;
    bool enteringTraversal = false;
    player11::traversal::ReleaseWait traversalWait;

    bool waitForTraversal(uint64_t now) {
        return traversalWait.begin(now, deadline, loading && !placed() && !syncWait.active() && !waitingForDash());
    }

    void traversalReleased(uint64_t now) {
        traversalWait.release(now, deadline);
    }

    player11::FirstSyncTick firstSync;
    bool waitForSync(uint32_t token, int64_t spawned, int64_t tick, uint64_t now) {
        if (!token || !loading || placed() || waitingForDash() || syncWait.active() ||
            expired(now) || spawned < 0 || spawned > tick) return false;
        syncWait = {token, spawned, tick, now};
        deadline = syncWait.deadline();
        return true;
    }
    void syncProgress(int64_t animationTick, uint64_t now) {
        syncWait.observe(animationTick, now);
        deadline = syncWait.deadline();
    }
    void syncStopped(uint64_t now) {
        syncWait = {};
        population = {};
        startingSync = {};
        deadline = now + 250;
    }
    bool quickSent = false;
    void waitForQuick(uint64_t now, int64_t age) {
        if (quickSent) return;
        quickSent = true;
        deadline = now + 250 + (std::min)(uint64_t(age / 1000), uint64_t{1000});
    }
    int64_t retryStatusAt = 0;
    bool statusWait = false, statusSent = false, changeReturn = false;
    void waitForStatus(uint64_t now) {
        if (statusWait) return;
        statusWait = true;
        retryStatusAt = 0;
        deadline = now + 2000;
    }
    void statusConfirmed(uint64_t now) {
        statusWait = statusSent = changeReturn = false;
        quickSent = false;
        deadline = now + 250;
    }
    struct PerkSwitch {
        int wanted = -1;
        uint64_t previous = 0;
        int64_t tick = -1;
        bool sent = false;
        bool active() const { return wanted >= 0; }
    } perkSwitch;
    void waitForPerk(int wanted, uint64_t previous, int64_t tick, uint64_t now) {
        if (perkSwitch.active()) return;
        perkSwitch = {wanted, previous, tick, false};
        deadline = now + 1800;
    }
    void perkConfirmed(uint64_t now) {
        perkSwitch = {};
        deadline = now + 250;
    }
    struct ChargeEntry {
        unsigned slot = 0;
        int64_t anchor = 0, last = 0;
        unsigned attempts = 0;
        std::optional<player11::PriorActionEvent> priorEvent;
    } chargeEntry;
    struct ModuleEntry {
        unsigned slot = 0;
        int64_t anchor = 0, last = -1;
        unsigned attempts = 0;
        uint64_t buttons = 0;
        bool timerOnly = false;
        int64_t loopShift = -1;
    } moduleEntry;
    std::vector<player11::IdleCheck> idleChecks;
    struct WindupTrace {
        unsigned slot = 0;
        int64_t tick = 0, last = 0;
        int events = -1;
    } windup;
    player11::IdleBinding bindIdle;
    std::optional<player11::IdleCheck> verifyBoundIdle;
#endif
    void recordApplied(unsigned slot, int64_t tick) {
#if defined(LABPLUS_STATE_MODULE)
        idleChecks.clear();
        bindIdle.reset();
        verifyBoundIdle.reset();
        windup = {};
        actorTrace.begin(slot, tick);
        playback = {slot, 0, tick, tick};
        traversalPose = {};
#endif
        refreshAmmo = false;
        observeSlot = slot;
        observedTick = tick;
    }
    bool observing() const {
#if defined(LABPLUS_STATE_MODULE)
        if (resumeTraversal.slot || traversalPose.active() || resumeAttack.slot || moduleEntry.slot || chargeEntry.slot ||
            bindIdle.slot || windup.slot || verifyBoundIdle || actorTrace.active() || playback.active()) return true;
#endif
        return observeSlot != 0;
    }
    unsigned takeObservation(int64_t tick) {
        if (!observeSlot || tick == observedTick) return 0;
        const auto slot = observeSlot;
        observeSlot = 0;
        return tick > observedTick ? slot : 0;
    }
    bool store(unsigned slot, const PlayerState& state) {
        if (slot < 1 || slot > slots.size() || !state.valid() || (owner && !(*owner == state.life))) return false;
        if (state.handPhase && state.handPhase->sampled != state.tick) return false;
        if (state.world && state.world->tick != state.tick) return false;
#if defined(LABPLUS_STATE_MODULE)
        approaches.activation.record(slot, state.traversal ? &*state.traversal : nullptr);
        if (resumeTraversal.slot == slot) resumeTraversal = {};
        if (traversalPose.frames.slot == slot) traversalPose = {};
        if (resumeAttack.slot == slot) resumeAttack = {};
        if (actorTrace.slot == slot) actorTrace.begin(0, 0);
        if (slot == bindIdle.slot) bindIdle.reset();
        if (slot == windup.slot) windup = {};
        if (slot == pendingItem) pendingItem = 0;
        if (slot == chargeEntry.slot) chargeEntry = {};
        if (slot == moduleEntry.slot) moduleEntry = {};
        if (slot == playback.slot) playback = {};
        if (checkSync.slot == slot) checkSync = {};
        captureIds[slot - 1] = 0;
#endif
        owner = state.life;
        slots[slot - 1] = state;
        return true;
    }
    const PlayerState* get(unsigned slot) const {
        if (slot < 1 || slot > slots.size() || !slots[slot - 1]) return nullptr;
        return &*slots[slot - 1];
    }
    // After requesting the normal dash exit, confirm the engine consumed
    // it before placement. Do not send it again or extend the deadline.
    bool waitingForDash() const { return dashDeadline != 0; }
    bool dashWaitExpired(uint64_t now) const { return waitingForDash() && now >= dashDeadline; }
    bool deferForDash(uint64_t now) {
        if (!loading || placed() || dashWaitExpired(now)) return false;
        auto state = mailbox.load();
        do {
            if (!isLoad(state.running)) return false;
        } while (!mailbox.compare_exchange_weak(state,
            Requests{0, state.queued ? state.queued : state.running}));
        if (!waitingForDash()) dashDeadline = now + 100;
        loading = 0;
        return true;
    }
    void dashStopped() { dashDeadline = 0; }
    void beginLoad(unsigned slot, uint64_t now) {
        input.clear("idle");
#if defined(LABPLUS_STATE_MODULE)
        traversalInputs = 0;
        resumeTraversal = {};
        traversalPose = {};
        enteringTraversal = false;
        traversalWait.prepare(approaches);
        syncWait = {};
        population = {};
        startingSync = {};
        bindIdle.reset();
        verifyBoundIdle.reset();
        windup = {};
        actorTrace.begin(0, 0);
        playback = {};
        statusWait = statusSent = changeReturn = false;
        quickSent = false;
        pendingItem = 0;
        resumeAttack = {};
        moduleEntry = {};
        chargeEntry = {};
#endif
        loading = slot;
        if (!waitingForDash()) deadline = now + 250;
        placements = 0;
    }
    bool placed() const { return loading && placements > 0; }
    // A buffered command can complete between two callbacks and be followed
    // by a physics step before we see its exact pose. Retry only on a later
    // simulation tick, within the original request's single deadline.
    bool tryPlacement(uint64_t now, int64_t tick) {
#if defined(LABPLUS_STATE_MODULE)
        if (syncWait.active() || traversalWait.active) return false;
#endif
        if (!loading || waitingForDash() || expired(now) || placements >= 3) return false;
        if (placements && (now < retryAt || tick <= placementTick)) return false;
        placementTick = tick;
        retryAt = now + 16;
        ++placements;
        return true;
    }
    unsigned pending() const { return loading; }
    bool expired(uint64_t now) const { return loading && now >= deadline; }
    std::string status() {
        std::string result = "Player only | Slots:";
        for (unsigned i = 1; i <= slots.size(); ++i) {
            if (const auto* slot = get(i)) result += " " + std::to_string(i) + (slot->sync ? "(sync)" : slot->traversal ? "(traversal, partial)" : "");
        }
        result += owner ? " | " + owner->level.name : " empty";
        result += " | " + input.status() + " | " + last;
        mailbox.store({});
        return result;
    }
};
