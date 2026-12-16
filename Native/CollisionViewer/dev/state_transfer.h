#pragma once

#include "../src/player_state.h"
#include "state_plugin_api.h"
#include "state_world_transfer.h"
#include <cstring>

namespace devStates {
// A private same-process handoff. No STL storage, handles or callbacks cross
// module boundaries. Object addresses in PlayerLifetime are equality guards.
class Transfer {
    unsigned char* output;
    const unsigned char* input;
    uint32_t capacity;
    uint32_t used = 0;
    bool valid = true;
    WorldTransfer worlds;

    void bytes(void* value, uint32_t size) {
        if (!valid || size > capacity - used) {
            valid = false;
            return;
        }
        if (input) std::memcpy(value, input + used, size);
        else std::memcpy(output + used, value, size);
        used += size;
    }

    template<class T>
    void field(T& value) {
        static_assert(std::is_arithmetic_v<T> || std::is_same_v<T, Vec3>);
        bytes(&value, sizeof(value));
    }
    void field(bool& value) {
        uint8_t flag = value ? 1 : 0;
        field(flag);
        if (flag > 1) valid = false;
        value = flag != 0;
    }
    void field(std::string& value) {
        if (value.size() > 512) {
            valid = false;
            return;
        }
        auto size = static_cast<uint32_t>(value.size());
        field(size);
        if (!valid || size > 512) {
            valid = false;
            return;
        }
        if (input) value.resize(size);
        if (size) bytes(value.data(), size);
    }
    template<class... T>
    void fields(T&... values) { (field(values), ...); }

    void events(player11::AnimEventSample& sample) {
        fields(sample.cursor, sample.processed, sample.built, sample.local, sample.ignoreEventTime);
    }

    void clip(player11::HandClip& leaf) {
        fields(leaf.path, leaf.name, leaf.start, leaf.ticksPerSecond, leaf.weight,
            leaf.scales[0], leaf.scales[1], leaf.scales[2], leaf.fraction, leaf.rate,
            leaf.lastEventFrame, leaf.frames, leaf.fps, leaf.wrap, leaf.counter);
    }

    bool leaves(std::vector<player11::HandClip>& list) {
        auto count = static_cast<uint32_t>(list.size());
        field(count);
        if (!valid || !count || count > player11::HandClips::limit) return false;
        if (input) list.resize(count);
        for (auto& leaf : list) clip(leaf);
        return valid;
    }

    bool clips(player11::HandClips& set) {
        fields(set.blending, set.interrupted);
        return leaves(set.leaves);
    }

    bool modelClocks(player11::ModelClocks& clocks) {
        if (!leaves(clocks.hands) || !leaves(clocks.item)) return false;
        field(clocks.seekable);
        return valid;
    }

    bool moduleAction(PlayerState& s) {
        bool present = bool(s.moduleAction);
        field(present);
        if (!valid || !present) return valid;
        if (!s.handPhase || !s.actionDeadlines) return false;
        if (input) s.moduleAction.emplace();
        auto& m = *s.moduleAction;
        auto count = static_cast<uint32_t>(m.values.size());
        fields(m.mode, m.chargeState, m.start, m.duration, m.progress, m.threshold, count);
        if (!valid || count > player11::ModuleAction::limit) return false;
        if (input) m.values.resize(count);
        for (auto& v : m.values) field(v);
        return modelClocks(m.clocks);
    }

    static bool activeCrucible(const PlayerState& s) {
        return s.abilities && s.abilities->crucible && s.abilities->crucible->active;
    }

    bool quickActions(PlayerState& s) {
        bool active = activeCrucible(s);
        bool sampled = s.quickAction.has_value();
        fields(active, sampled);
        if (!valid) return false;
        if (input && active) {
            if (!s.abilities || !s.abilities->crucible) return false;
            s.abilities->crucible->active = true;
        }
        if (!sampled) return true;
        if (input) s.quickAction.emplace();
        auto& q = *s.quickAction;
        fields(q.token, q.primary, q.next, q.missed, q.switchBack, q.wants);
        return valid;
    }

    bool temporaryPose(PlayerState& s) {
        bool present = s.temporaryPose.has_value();
        field(present);
        if (!valid || !present) return valid;
        if (!s.quickAction || !s.handPhase || s.quickAction->token != s.handPhase->held) return false;
        if (input) s.temporaryPose.emplace();
        auto& pose = *s.temporaryPose;
        field(pose.variant);
        return valid && pose.variant >= 0 && pose.variant <= 3 && modelClocks(pose.clocks);
    }

    bool world(PlayerState& s) {
        bool present = bool(s.world);
        field(present);
        if (!valid || !present) return valid;
        auto tick = s.world ? s.world->tick : int64_t{};
        auto size = s.world ? s.world->capacity : 0u;
        auto entities = s.world ? static_cast<uint32_t>(s.world->entities.size()) : 0u;
        auto details = s.world ? static_cast<uint32_t>(s.world->details.size()) : 0u;
        fields(tick, size, entities, details);
        if (!valid || tick != s.tick) return false;
        auto byte = [&](uint8_t& value) { field(value); return valid; };
        if (!input) return worlds.write(*s.world, byte);
        auto frame = std::make_shared<player11::WorldFrame>();
        frame->tick = tick;
        frame->capacity = size;
        if (!worlds.read(*frame, entities, details, byte)) return false;
        s.world = std::move(frame);
        return true;
    }

    bool actors(PlayerState& s) {
        auto count = static_cast<uint32_t>(s.actorAnimations.size());
        field(count);
        if (!valid || count > player11::ActorAnimation::limit || (count && !s.world)) return false;
        if (input) s.actorAnimations.resize(count);
        for (auto& actor : s.actorAnimations) {
            fields(actor.index, actor.node, actor.previous, actor.start, actor.updated, actor.pending);
            events(actor.events);
            if (!clips(actor.clips)) return false;
            // Each leaf has exactly one sync record, in the same order.
            if (input) actor.sync.resize(actor.clips.leaves.size());
            if (actor.sync.size() != actor.clips.leaves.size()) return false;
            for (auto& sync : actor.sync) fields(sync.data, sync.group, sync.flags);
        }
        return valid;
    }

    bool charge(PlayerState& s) {
        bool present = bool(s.blade);
        field(present);
        if (!valid || !present) return valid;
        if (!s.handPhase) return false;
        if (input) s.blade.emplace();
        auto& b = *s.blade;
        bool model = bool(b.model);
        auto count = static_cast<uint32_t>(b.values.size());
        fields(b.token, b.mode, b.count, b.state, b.previous, b.percent, b.last, b.discharge, b.trigger,
            b.start, b.duration, b.lastDuration, b.nominal, b.once, b.playing, b.fx, count);
        if (!valid || count > player11::BladeCharge::limit) return false;
        if (input) b.values.resize(count);
        for (auto& v : b.values) field(v);
        field(model);
        if (model) {
            if (input) b.model.emplace();
            if (!clips(*b.model)) return false;
        }
        return valid;
    }

    bool route(std::optional<player11::AnimationRoute>& value) {
        bool present = bool(value);
        field(present);
        if (!valid || !present) return valid;
        if (input) value.emplace();
        auto& r = *value;
        auto nodes = uint8_t(r.nodes.size());
        auto actions = uint8_t(r.events.size());
        fields(r.index, r.edgeNode, r.edge, r.destWeb, r.destState, r.viaWeb, r.viaState,
            r.startFrame, r.interruptPath, r.interruptBlend, r.blendEvents, nodes, actions);
        if (!valid || nodes > 32 || actions > 11) return false;
        if (input) {
            r.nodes.resize(nodes);
            r.events.resize(actions);
        }
        for (auto& index : r.nodes) field(index);
        for (auto& e : r.events) fields(e.slot, e.subWeb, e.state, e.viaWeb, e.viaState, e.number, e.priority);
        return valid;
    }

    bool timeline(PlayerState& s) {
        if (s.handPhase) {
            auto& h = *s.handPhase;
            if (!route(h.route)) return false;
            bool item = bool(h.itemClips);
            field(item);
            if (item) {
                if (input) h.itemClips.emplace();
                if (!clips(*h.itemClips)) return false;
            }
        }
        for (auto& actor : s.actorAnimations) if (!route(actor.route)) return false;
        bool queued = bool(s.events);
        field(queued);
        if (!valid || !queued) return valid;
        if (!s.world) return false;
        if (input) s.events.emplace();
        auto& entries = s.events->entries;
        auto count = uint16_t(entries.size());
        field(count);
        if (!valid || count > player11::EventQueue::limit) return false;
        if (input) entries.resize(count);
        for (auto& e : entries) fields(e.serial, e.remaining, e.receiver, e.definition, e.arguments);
        return valid;
    }

    static bool hasTimeline(const PlayerState& s) {
        return s.events || (s.handPhase && (s.handPhase->route || s.handPhase->itemClips)) ||
            std::any_of(s.actorAnimations.begin(), s.actorAnimations.end(),
                [](const auto& a) { return a.route.has_value(); });
    }

    template<class T>
    bool syncCount(std::vector<T>& list, uint16_t limit) {
        if (list.size() > limit) return false;
        auto count = static_cast<uint16_t>(list.size());
        field(count);
        if (!valid || count > limit) return false;
        if (input) list.resize(count);
        return true;
    }

    void member(player11::SyncMember& m) {
        auto& e = m.entity;
        fields(e.index, e.id, e.generation, e.type, e.think, e.pool, m.spawned);
    }

    void member(std::optional<player11::SyncMember>& m) {
        bool present = m.has_value();
        field(present);
        if (!valid || !present) return;
        if (input) m.emplace();
        member(*m);
    }

    bool syncLeaves(std::vector<player11::SyncEventLeaf>& list) {
        if (!syncCount(list, 128)) return false;
        for (auto& leaf : list) {
            field(leaf.model);
            clip(leaf.clip);
        }
        return valid;
    }

    bool syncFrame(PlayerState& s, uint32_t schema) {
        field(s.tick);
        if (!valid) return false;
        if (input) s.sync.emplace();
        auto& frame = *s.sync;
        auto& scene = frame.scene;
        member(scene.controller);
        member(scene.player);
        if (!syncCount(scene.participants, 128)) return false;
        for (auto& role : scene.participants) {
            fields(role.type, role.index, role.thirdPerson);
            member(role.instance);
            member(role.target);
        }
        fields(scene.tick, scene.start, scene.updated, scene.node, scene.camera);
        events(scene.events);
        bool sampled = scene.clips.has_value();
        fields(scene.animation, sampled);
        if (!valid) return false;
        if (sampled) {
            if (input) scene.clips.emplace();
            if (!clips(*scene.clips)) return false;
        }
        fields(frame.bindings, frame.window.models);
        if (!syncCount(frame.health, 257)) return false;
        for (auto& hp : frame.health) field(hp);
        auto& window = frame.window;
        if (!syncLeaves(window.leaves) || !syncLeaves(window.silent)) return false;
        if (!syncCount(window.markers, 4096)) return false;
        for (auto& marker : window.markers) {
            if (!input && marker.leaf >= window.leaves.size()) return false;
            auto index = static_cast<uint8_t>(marker.leaf);
            fields(index, marker.frame, marker.number, marker.id);
            if (!valid || index >= window.leaves.size()) return false;
            if (input) marker.leaf = index;
        }
        if (schema >= 21) {
            // A resolved leaf with no past markers still has an owner.
            if (!syncCount(frame.tracks, 33)) return false;
            for (auto& track : frame.tracks) {
                fields(track.leaf, track.owner, track.local);
                if (!syncCount(track.rows, 256)) return false;
                for (auto& row : track.rows) fields(row.marker, row.start, row.triggered);
            }
        }
        if (schema >= 22) {
            bool present = frame.entry.has_value();
            field(present);
            if (!valid) return false;
            if (present) {
                if (input) frame.entry.emplace();
                auto& entry = *frame.entry;
                fields(entry.interaction, entry.subweb, entry.state);
                for (auto& value : entry.transform) field(value);
                fields(entry.priority, entry.slowMotion);
            }
        }
        return valid && s.valid();
    }

    bool traversal(PlayerState& s, uint32_t schema) {
        using namespace player11::traversal;
        uint32_t mask = s.traversal ? s.traversal->mask() : 0;
        field(mask);
        if (!valid || mask >= (1u << Count)) return false;
        if (!mask) return !s.traversal;
        if (input) s.traversal.emplace();
        auto& f = *s.traversal;
        for (unsigned i = 0; i < Count; ++i) {
            if (!(mask & (1u << i))) continue;
            if (input) f.phases[i].emplace();
            auto& phase = *f.phases[i];
            fields(phase.state, phase.previous, phase.next, phase.transition);
        }
        fields(f.shared, f.movement, f.inhibit, f.hideHands, f.ledgePlaying, f.barPlaying,
            f.ledgeStamp, f.barStamp);
        if (f.phases[Ledge]) {
            auto& a = f.ledge;
            fields(a.destination, a.align, a.start, a.end, a.serial, a.seed);
        }
        if (f.phases[WallGrab]) fields(f.grab.normal, f.grab.align, f.grab.mount, f.grab.dismount);
        if (f.phases[Climb]) {
            auto& a = f.climb;
            fields(a.anchor, a.normal, a.direction, a.view, a.angles, a.attached, a.animation,
                a.moving, a.speed, a.anim, a.mover);
        }
        if (f.phases[Gravity]) fields(f.gravity.anchor, f.gravity.normal, f.gravity.direction, f.gravity.disconnect);
        if (f.phases[Spring]) fields(f.spring.velocity, f.spring.ground, f.spring.next);
        if (f.phases[Bar]) {
            auto& a = f.bar;
            fields(a.origin, a.offset, a.velocity, a.axis[0], a.axis[1], a.axis[2], a.next, a.serial, a.trigger);
        }
        if (schema >= 24) {
            bool entry = bool(f.approach);
            field(entry);
            if (!valid) return false;
            if (entry) {
                if (input) f.approach.emplace();
                auto& a = *f.approach;
                fields(a.tick, a.origin, a.velocity, a.nonPushed, a.relativeVelocity, a.acceleration,
                    a.previousVelocity, a.previousRelative, a.previousNonPushed, a.playerPrevious,
                    a.jumps, a.usedJump, a.usedDouble, a.needsRelease, a.forward);
            }
        }
        if (schema >= 25) {
            bool aligned = bool(f.aligned);
            field(aligned);
            if (!valid) return false;
            if (aligned) {
                if (input) f.aligned.emplace();
                auto& a = *f.aligned;
                fields(a.spawn, a.alias, a.synced, a.start);
                if (!leaves(a.leaves)) return false;
            }
        }
        if (schema >= 26) {
            bool contact = bool(f.contact);
            field(contact);
            if (!valid) return false;
            if (contact) {
                if (input) f.contact.emplace();
                auto& c = *f.contact;
                fields(c.left, c.right, c.grab, c.wait, c.found, c.origin, c.angles, c.forward, c.lateral);
            }
        }
        if (schema >= 27) {
            bool complete = !f.handTree.empty();
            field(complete);
            if (!valid || (complete && !leaves(f.handTree))) return false;
        }
        if (schema >= 28) {
            bool mix = bool(f.handBlend);
            field(mix);
            if (!valid) return false;
            if (mix) {
                if (input) f.handBlend.emplace();
                auto& b = *f.handBlend;
                fields(b.previousStart, b.alpha, b.rate, b.declaration);
            }
        }
        bool body = bool(f.body);
        field(body);
        if (!valid || !body) return valid;
        if (input) f.body.emplace();
        fields(f.body->node, f.body->start, f.body->updated);
        if (!route(f.body->route)) return false;
        bool playing = bool(f.body->clips);
        field(playing);
        if (!valid || !playing) return valid;
        if (input) f.body->clips.emplace();
        return clips(*f.body->clips);
    }

    bool player(PlayerState& s, uint32_t schema) {
        auto& life = s.life;
        fields(life.level.map, life.level.world, life.level.name, life.player, life.record, life.user,
            life.id, life.generation, life.respawns, life.spawned, life.campaignSlot);
        if (schema >= 20) {
            // Older scene slots end at the last scene field. From v29 the
            // optional world uses the same codec as an ordinary slot.
            bool scene = s.sync.has_value();
            field(scene);
            if (!valid) return false;
            if (scene) {
                if (!syncFrame(s, schema)) return false;
                if (schema >= 29 && (!world(s) || !actors(s) || !timeline(s))) return false;
                return valid && s.valid();
            }
        }
        fields(s.tick, s.origin, s.angles, s.velocity, s.nonPushed, s.relativeVelocity, s.acceleration,
            s.previousVelocity, s.previousRelative, s.previousNonPushed, s.playerPrevious);
        fields(s.jumps, s.usedJump, s.usedDouble, s.extra, s.shape, s.needsRelease,
            s.lastJump, s.lastDouble, s.lastGround, s.health, s.armor, s.maxHealth, s.maxArmor,
            s.launcher, s.flame);
        for (auto& gear : s.equipment) {
            fields(gear.owned, gear.charges, gear.start, gear.duration, gear.recharge, gear.reuse);
        }
        auto count = static_cast<uint32_t>(s.ammo.size());
        field(count);
        if (!valid || count > 32) return false;
        if (input) s.ammo.resize(count);
        for (auto& ammo : s.ammo) fields(ammo.pool, ammo.token, ammo.capacity, ammo.extra, ammo.count);
        if (schema >= 2) {
            bool hasSupport = s.support.has_value();
            field(hasSupport);
            if (hasSupport) {
                if (input) s.support.emplace();
                fields(s.support->lastOnGround, s.support->groundPlane);
            }
        }
        if (schema >= 3) {
            bool known = s.abilities.has_value();
            field(known);
            if (known) {
                if (input) s.abilities.emplace();
                auto& a = *s.abilities;
                bool dash = a.dash.has_value(), punch = a.punch.has_value(), sword = a.crucible.has_value();
                fields(dash, punch, sword);
                if (dash) {
                    if (input) a.dash.emplace();
                    auto& d = *a.dash;
                    fields(d.token, d.pips, d.maximum, d.current, d.previous, d.lastUpdate, d.lastRegen, d.delay,
                        d.pause, d.remaining, d.paused, d.refresh, d.fromEmpty, d.start, d.control, d.regenStart,
                        d.next, d.lastDelay);
                }
                if (punch) {
                    if (input) a.punch.emplace();
                    auto& p = *a.punch;
                    fields(p.token, p.charge, p.upgraded, p.lastUsed);
                }
                if (sword) {
                    if (input) a.crucible.emplace();
                    auto& c = *a.crucible;
                    fields(c.token, c.current, c.previous, c.maximum, c.pips);
                }
                if (dash) {
                    // In v3 the timer was present without the normal gain lock.
                    // Reconstruct only old slots. New slots carry the actual bit.
                    if (schema >= 4) field(a.dash->gainDisabled);
                    else if (input) a.dash->gainDisabled = a.dash->remaining > 0;
                }
            }
        }
        if (schema >= 5) {
            bool sampled = s.handPhase.has_value();
            field(sampled);
            if (sampled) {
                if (input) s.handPhase.emplace();
                auto& p = *s.handPhase;
                fields(p.sampled, p.start, p.updated, p.node, p.previous, p.pathIndex, p.pathSize,
                    p.held, p.switching, p.queued);
                events(p.handsEvents);
                events(p.itemEvents);
                if (p.sampled != s.tick) return false;
                if (schema >= 6) {
                    bool hasClips = p.clips.has_value();
                    field(hasClips);
                    if (hasClips) {
                        if (input) p.clips.emplace();
                        if (!clips(*p.clips)) return false;
                    }
                }
            }
        }
        if (schema >= 7) {
            bool selected = s.selection.has_value();
            field(selected);
            if (selected) {
                if (input) s.selection.emplace();
                fields(s.selection->primary, s.selection->previous);
                if (!s.selection->valid()) return false;
            }
        }
        if (schema >= 8 && !world(s)) return false;
        if (schema >= 9 && !actors(s)) return false;
        if (schema >= 10 && !charge(s)) return false;
        if (schema >= 11 && !timeline(s)) return false;
        if (schema >= 12) {
            bool sampled = s.held.has_value();
            field(sampled);
            if (sampled) {
                if (input) s.held.emplace();
                field(s.held->buttons);
            }
        }
        if (schema >= 13) {
            bool sampled = s.actionDeadlines.has_value();
            field(sampled);
            if (sampled) {
                if (input) s.actionDeadlines.emplace();
                auto& clocks = *s.actionDeadlines;
                fields(clocks.token, clocks.definition, clocks.modifier,
                    clocks.fireAt[0], clocks.fireAt[1], clocks.chargeAt, clocks.cooldownStart);
            }
        }
        if (schema >= 14 && !moduleAction(s)) return false;
        if (schema >= 15 && !quickActions(s)) return false;
        if (schema >= 16 && !temporaryPose(s)) return false;
        if (schema >= 17) field(s.continuingAttack);
        if (schema >= 18) {
            bool present = s.graphTail.has_value();
            field(present);
            if (!valid) return false;
            if (present) {
                if (input) s.graphTail.emplace();
                auto& tail = *s.graphTail;
                fields(tail.previousStart, tail.cost, tail.changeId, tail.models);
            }
        }
        if (schema >= 19) {
            bool present = s.loopPrefix.has_value();
            field(present);
            if (!valid) return false;
            if (present) {
                if (input) s.loopPrefix.emplace();
                fields(s.loopPrefix->signature, s.loopPrefix->count);
            }
        }
        if (schema >= 23 && !traversal(s, schema)) return false;
        return valid && s.valid();
    }

    Transfer(unsigned char* out, const unsigned char* in, uint32_t n) :
        output(out), input(in), capacity(n) {}

public:
    static bool save(const PlayerStateSession& session, unsigned char* out, uint32_t n, uint32_t* length) {
        if (!out || !length || n > maxTransferBytes || session.pending() || session.hasRequest()) return false;
        Transfer transfer(out, nullptr, n);
        // Keep the oldest lossless format. Older modules must refuse
        // transfers that would discard newer fields, including actor animations.
        uint32_t schema = 1;
        for (unsigned index = 1; index <= 10; ++index) {
            const auto* slot = session.get(index);
            if (!slot) continue;
            if (slot->traversal) {
                if (slot->traversal->handBlend && schema < 28) schema = 28;
                if (!slot->traversal->handTree.empty() && schema < 27) schema = 27;
                if (slot->traversal->contact && schema < 26) schema = 26;
                if (slot->traversal->aligned && schema < 25) schema = 25;
                if (slot->traversal->approach && schema < 24) schema = 24;
                else if (schema < 23) schema = 23;
                continue;
            }
            if (slot->sync) {
                if (slot->world) {
                    schema = 29;
                    break;
                }
                if (slot->sync->entry && schema < 22) schema = 22;
                if (!slot->sync->tracks.empty() && schema < 21) schema = 21;
                if (schema < 20) schema = 20;
                continue;
            }
            if (slot->loopPrefix && schema < 19) schema = 19;
            if (slot->graphTail && schema < 18) schema = 18;
            if (slot->continuingAttack && schema < 17) schema = 17;
            if (slot->temporaryPose && schema < 16) schema = 16;
            if (schema < 15 && (slot->quickAction || activeCrucible(*slot))) schema = 15;
            if (slot->moduleAction && schema < 14) schema = 14;
            if (slot->actionDeadlines && schema < 13) schema = 13;
            if (slot->held && schema < 12) schema = 12;
            if (schema < 11 && hasTimeline(*slot)) schema = 11;
            if (slot->blade && schema < 10) schema = 10;
            if (!slot->actorAnimations.empty() && schema < 9) schema = 9;
            if (slot->world && schema < 8) schema = 8;
            if (slot->selection && schema < 7) schema = 7;
            if (slot->handPhase && slot->handPhase->clips && schema < 6) schema = 6;
            if (slot->handPhase && schema < 5) schema = 5;
            if (slot->abilities && slot->abilities->dash && schema < 4) schema = 4;
            if (slot->abilities && schema < 3) schema = 3;
            if (slot->support && schema < 2) schema = 2;
        }
        bool blocked = session.blocked();
        transfer.fields(schema, blocked);
        for (unsigned index = 1; index <= 10; ++index) {
            const auto* slot = session.get(index);
            bool filled = slot != nullptr;
            transfer.field(filled);
            if (!transfer.valid) return false;
            if (slot) {
                auto copy = *slot;
                if (!transfer.player(copy, schema)) return false;
            }
        }
        *length = transfer.used;
        return transfer.valid;
    }

    // Only called on a fresh module. The host discards a candidate on failure.
    static bool restore(PlayerStateSession& session, const unsigned char* in, uint32_t n) {
        if (!in || !n || n > maxTransferBytes || session.active() || session.blocked()) return false;
        Transfer transfer(nullptr, in, n);
        uint32_t schema = 0;
        bool blocked = false;
        transfer.fields(schema, blocked);
        if (!transfer.valid || (schema < 1 || schema > 29)) return false;
        std::array<std::optional<PlayerState>, 10> slots{};
        const PlayerLifetime* owner = nullptr;
        for (auto& state : slots) {
            bool filled = false;
            transfer.field(filled);
            if (!transfer.valid) return false;
            if (filled) {
                auto& slot = state.emplace();
                if (!transfer.player(slot, schema) || (owner && !(*owner == slot.life))) return false;
                owner = &slot.life;
            }
        }
        if (transfer.used != n) return false;
        for (unsigned i = 0; i < slots.size(); ++i) {
            if (slots[i] && !session.store(i + 1, *slots[i])) return false;
        }
        session.finish("Development module updated.", blocked);
        return true;
    }
};
}
