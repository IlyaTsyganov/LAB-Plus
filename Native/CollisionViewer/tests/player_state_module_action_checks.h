#pragma once

#include "../src/player_state_module_action.h"
#include "player_state_idle_checks.h"
#include <limits>
#include <stdexcept>

inline void moduleActionChecks() {
    using namespace player11;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    constexpr uintptr_t player = 0x1000, item = 0x20000, declaration = 0x25000, payload = 0x30000;
    constexpr uint32_t token = 823;
    constexpr int64_t sampled = 2000000, anchor = 5000000, tick = 5100000, nominal = 1000000;
    auto bound = [] { return true; };

    // Only the active mode has a valid declaration. Reading the other slot
    // must fail even though both modes share the live charge storage.
    for (int mode : {0, 1}) {
        idle_fixture::Image m;
        const auto mod = item + 0x3310 + mode * 984;
        m.put(player + hands + 0x338, player);
        m.put(player + rightItem, token);
        m.put(player + rightItem + 8, item);
        m.put(item + 0xb0, player);
        m.put(item + 0x19d0, mode);
        m.put(mod + 8, declaration);
        m.put(mod + 0xc0, nominal);
        m.put(mod + 0x178, int64_t{-1});
        m.put(item + 0x3144, 2);
        m.put(item + 0x3198, int64_t{-1});
        m.put(item + 0x31f0, .25f);
        m.put(item + 0x31f8, payload);
        m.put(item + 0x3200, 2);
        m.put(item + 0x3204, 4);
        m.put(payload, 7.f);
        m.put(payload + 4, 8.f);
        auto action = [&](int64_t time, int64_t duration) {
            m.put(item + 0x3188, time - duration);
            m.put(item + 0x31b0, duration);
            m.put(item + 0x3150, float(duration) / nominal);
            return sampleAction(m, player, item, token, bound);
        };
        auto source = action(sampled, 400000);
        check(source && source->mode == mode, "read the active mode at capture");
        auto prior = actionParameters(m, item, *source, bound);
        check(prior && prior->values.size() == 2, "read the source event");
        HandClip clip;
        clip.path = 1;
        clip.name = "first.motion";
        clip.frames = 90;
        clip.fps = 30;
        clip.weight = clip.rate = clip.scales[0] = clip.scales[1] = clip.scales[2] = 1.f;
        clip.ticksPerSecond = int64_t(gameTimerTicksPerSecond);
        clip.start = source->started;
        ModelClocks clocks;
        clocks.seekable = true;
        clocks.hands.push_back(clip);
        clip.name = "second.motion";
        clocks.item.push_back(clip);
        auto saved = describeModule(*source, *prior, clocks);
        prior->values[0] = -1.f;
        check(saved.valid(sampled) && saved.mode == mode && saved.chargeState == 2 &&
            saved.start == sampled - 400000 && saved.duration == 400000 && saved.progress == .4f &&
            saved.threshold == .25f && saved.values[0] == 7.f, "the slot owns its clocks and payload");

        m.put(item + 0xb0, player + 8);
        check(!action(tick, 300000), "a different owner cannot supply the live mode");
        m.put(item + 0xb0, player);
        auto current = action(tick, 300000);
        check(bool(current), "read the matching live action");
        auto params = actionParameters(m, item, *current, bound);
        check(bool(params), "read live parameters after rebind");
        const int64_t before = current->started, after = anchor - saved.duration;
        ModelClockPlan models;
        for (uintptr_t at : {player + hands + 0xfa8 + 0x600, uintptr_t{0x28028}, uintptr_t{0x29028}}) {
            models.clocks.push_back({at, before, after});
            m.put(at, before);
        }
        auto plan = [&] {
            return planModuleAction(m, item, saved, sampled, anchor, tick, *current, *params, models);
        };
        const auto original = m.bytes;
        auto seek = plan();
        check(seek && seek->edits.size() == 4 && !seek->eventOwner && !seek->eventList &&
            seek->edits.back().at == item + 0x3188 && seek->edits.back().width == sizeof(int64_t) &&
            seek->edits.back().before == before && seek->edits.back().after == after &&
            tick - after == saved.duration + tick - anchor && original == m.bytes,
            "rebase only the running start and model clocks at the load anchor");
        auto onlyClocks = [&](const std::optional<WindupPlan>& p) {
            if (!p || p->edits.size() != models.clocks.size()) return false;
            for (size_t i = 0; i < p->edits.size(); ++i) {
                const auto& edit = p->edits[i];
                const auto& clock = models.clocks[i];
                if (edit.at != clock.address || edit.before != clock.before ||
                    edit.after != clock.after || edit.width != sizeof(int64_t)) return false;
            }
            return true;
        };
        auto reject = [&](auto& field, auto replacement, const char* reason) {
            const auto priorValue = field;
            field = replacement;
            check(!plan(), reason);
            field = priorValue;
        };
        reject(params->token, token + 1, "event supplied by a different owner");
        reject(current->mode, 1 - mode, "mode changed");
        reject(current->charge, 3, "charge state changed");
        reject(saved.clocks.seekable, false, "diagnostic tree cannot authorize a seek");
        reject(current->suspended, tick - 1, "suspended charge");
        reject(current->duration, current->duration + 1, "elapsed time no longer matches the live start");
        reject(saved.duration, saved.duration - 1, "source duration no longer matches the source start");
        reject(current->progress, .5f, "nonlinear live progress");
        reject(saved.progress, .5f, "nonlinear saved progress");
        reject(current->eventValues, 3, "payload count changed");
        reject(current->eventPercent, .2f, "threshold changed during observation");
        reject(params->values[1], 9.f, "event values changed at equal length");
        reject(saved.threshold, .2f, "target threshold differs from the native event");
        reject(saved.values[0], std::numeric_limits<float>::quiet_NaN(), "invalid stored parameter");
        models.clocks.pop_back();
        check(!plan(), "incomplete model clock plan");
        models.clocks.push_back({0x29028, before, after});
        auto at = [&](int64_t applied) {
            return planModuleAction(m, item, saved, sampled, applied, tick, *current, *params, models);
        };
        check(!at(sampled - 1) && !at(tick + 1) && !at(tick - 250001), "invalid or expired bind window");
        m.put(mod + 0xc0, nominal * 2);
        check(!plan(), "a different nominal duration invalidates the measured progress");
        m.put(mod + 0xc0, nominal);
        m.put(mod + 0x178, tick);
        check(!plan(), "one-shot timing cannot be resumed");
        m.put(mod + 0x178, int64_t{-1});
        m.put(declaration + 0x5d0, uint8_t{1});
        check(!plan(), "automatic completion cannot be crossed");
        m.put(declaration + 0x5d0, uint8_t{});
        auto ending = saved;
        ending.duration = nominal - (tick - anchor);
        ending.start = sampled - ending.duration;
        ending.progress = float(ending.duration) / nominal;
        check(!planModuleAction(m, item, ending, sampled, anchor, tick, *current, *params, models),
            "the delayed seek would already reach the end of the action");

        auto fresh = *current;
        fresh.eventValues = 0;
        fresh.eventPercent = 0;
        const PriorActionEvent empty{token, 0, {}};
        auto join = [&] { return planModuleAction(m, item, saved, sampled, anchor, tick, fresh, empty, models); };
        check(!join(), "a pre-existing action cannot discard the stored event");
        fresh.started = anchor;
        fresh.duration = tick - anchor;
        fresh.progress = float(fresh.duration) / nominal;
        const auto joined = join();
        check(joined && joined->edits.size() == 4 && !joined->eventOwner && !joined->eventList &&
            joined->edits.back().at == item + 0x3188, "new action leaves event creation to the engine");

        auto held = saved;
        held.clocks.seekable = false;
        held.threshold = 0;
        held.values.clear();
        check(timedHold(held, HeldActions::mod | HeldActions::zoom) &&
            !timedHold(held, 0) && !timedHold(held, HeldActions::mod | HeldActions::attack) &&
            !timedHold(held, HeldActions::mod | HeldActions::attack2), "only a held modifier can resume");
        auto freshPlan = [&] { return planFreshCharge(m, item, held, sampled, anchor, tick, fresh, empty); };
        const auto timer = freshPlan();
        check(timer && timer->edits.size() == 1 && timer->edits[0].at == item + 0x3188 &&
            timer->edits[0].before == fresh.started && timer->edits[0].after == anchor - held.duration,
            "an active timer on a resting pose never writes the model or the payload");
        auto refuse = [&](auto& value, auto changed) {
            const auto priorValue = value;
            value = changed;
            check(!freshPlan(), "invalid or stale charge must not rebind");
            value = priorValue;
        };
        refuse(fresh.mode, 1 - mode);
        refuse(fresh.charge, 1);
        refuse(fresh.started, anchor - 1);
        refuse(fresh.duration, fresh.duration - 1);
        refuse(fresh.suspended, tick);
        refuse(fresh.attackInput, uint8_t{1});
        refuse(fresh.triggered, uint8_t{1});
        refuse(fresh.eventValues, 1);
        refuse(fresh.eventPercent, .5f);
        refuse(fresh.progress, .7f);
        refuse(held.progress, .7f);
        refuse(held.threshold, .2f);
        refuse(held.duration, held.duration + 1);
        refuse(held.chargeState, 4);
        check(!planFreshCharge(m, item, held, sampled, anchor, tick, fresh, *params),
            "an existing engine event cannot be replaced");
        held.chargeState = 3;
        held.duration = nominal;
        held.start = sampled - nominal - 50000;
        held.progress = held.threshold = 1;
        held.values = {1.f};
        const auto capped = freshPlan();
        check(capped && capped->edits.size() == 1 && capped->edits[0].after == anchor - nominal,
            "full charge leaves the native completion step to the engine");
        refuse(held.duration, nominal - 1);
        refuse(held.threshold, .5f);
        refuse(held.progress, .99999f);
        m.put(declaration + 0x5d0, uint8_t{1});
        check(!freshPlan(), "automatic completion cannot receive a charge seek");
        m.put(declaration + 0x5d0, uint8_t{});
        m.put(mod + 0x178, nominal);
        check(!freshPlan(), "one-shot timer override");
        m.put(mod + 0x178, int64_t{-1});

        saved.chargeState = current->charge = 3;
        saved.progress = current->progress = 1;
        saved.duration = current->duration = nominal;
        saved.start = sampled - nominal;
        current->started = tick - nominal;
        check(onlyClocks(plan()), "a full held action retains its gameplay start");
        reject(current->duration, nominal - 1, "held duration differs");
        reject(params->values[0], 6.f, "held action event differs");
        saved.start = current->started = -1;
        saved.chargeState = current->charge = 0;
        saved.duration = current->duration = 0;
        saved.progress = current->progress = 0;
        check(onlyClocks(plan()), "matching action without a timer changes only model clocks");
        reject(current->progress, .1f, "untimed progress differs");
        reject(saved.threshold, .3f, "untimed action retains a different event threshold");
        reject(params->values[0], 6.f, "untimed action retains different event parameters");
        saved.chargeState = current->charge = 2;
        check(!plan(), "a running charge requires real starts");
    }

    ActionSample a;
    a.started = a.cooldownStart = anchor - 1;
    a.fireAt = {anchor, anchor};
    a.chargeAt = anchor;
    check(canRebindDeadlines(a, anchor), "expired deadlines at the equip boundary may rebind");
    auto blocked = [&](auto& field, auto value) {
        const auto prior = field;
        field = value;
        check(!canRebindDeadlines(a, anchor), "the new owner already consumed input or assigned a deadline");
        field = prior;
    };
    blocked(a.attackInput, uint8_t{1});
    blocked(a.triggered, uint8_t{1});
    blocked(a.started, anchor);
    blocked(a.cooldownStart, anchor);
    blocked(a.fireAt[0], anchor + 1);
    blocked(a.fireAt[1], anchor + 1);
    blocked(a.chargeAt, anchor + 1);
}
