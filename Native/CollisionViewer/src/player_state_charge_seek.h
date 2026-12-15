#pragma once

#include "player_state_action_event.h"
#include "player_state_blade.h"
#include "player_state_idle.h"

namespace player11 {
// An ordinary Destroyer Blade wind-up, before the held loop. Seek within
// the same live action. The item owns timed sounds. The event
// builder removes future markers by frame and retains earlier ones by ID,
// loop, init counter and live leaf. Never transplant or edit those records.
inline bool windupLayoutMatches(const GraphLookup& lookup) {
    constexpr auto list = "idList < idAnimEventHandler::trackedEvent_t , TAG_MD6_ANIMEVENTS , false >";
    constexpr auto tracked = "idAnimEventHandler::trackedEvent_t";
    return bladeLayoutMatches(lookup) && idleLayoutMatches(lookup) && resetLayoutMatches(lookup) &&
        hudField(lookup, "idDeclWeapon", "chargeInfo", "idDeclWeapon::chargeInfo_t", 0x3d0, 600) &&
        hudField(lookup, "idDeclWeapon::chargeInfo_t", "fireAtFullCharge", "bool", 0x200, 1) &&
        hudField(lookup, "idWeapon::chargeParms_t", "chargeSuspendTime", timeType, 0x58, 8) &&
        hudField(lookup, "idList < float , TAG_IDLIST , false >", "size", "int", 12, 4) &&
        hudField(lookup, list, "list", "idAnimEventHandler::trackedEvent_t*", 0, 8) &&
        hudField(lookup, list, "size", "int", 12, 4) && lookup(tracked).size == 48 &&
        hudField(lookup, tracked, "eventNum", "short", 0x10, 2) &&
        hudField(lookup, tracked, "initCounter", "unsigned char", 0x12, 1) &&
        hudField(lookup, tracked, "anim", "idMD6Anim*", 0x18, 8) &&
        hudField(lookup, tracked, "eventFrame", "float", 0x20, 4) &&
        hudField(lookup, tracked, "loopCount", "short", 0x24, 2) &&
        hudField(lookup, tracked, "leaf", "idMD6Leaf*", 0x28, 8);
}

inline bool windupSample(const HandPhase& h, const BladeCharge& b, bool entering = false) {
    if (!h.valid(h.sampled) || !b.valid(h.sampled) || !h.clips || !b.model ||
        !h.held || h.held != b.token || h.switching || h.queued || h.updated != h.sampled ||
        h.node != 138 || h.previous != 140 || h.pathSize != 3 || h.pathIndex != 1 ||
        !idle_detail::quiet(h.handsEvents, h.sampled) || !idle_detail::quiet(h.itemEvents, h.sampled, true) ||
        h.handsEvents.processed != h.sampled || h.itemEvents.processed != h.sampled ||
        b.mode != 1 || b.state != 2 || b.previous != 1 || !b.playing || !b.fx ||
        b.discharge != 0 || b.last != b.percent || b.start < 0 || b.start > h.start ||
        b.duration != h.sampled - b.start || b.duration != b.lastDuration ||
        b.nominal != 1999920 || b.once != -1 || b.duration <= 0 || b.duration >= b.nominal ||
        std::abs(b.percent - float(b.duration) / b.nominal) > .00001f) return false;
    auto valid = [&](const HandClips& clips, const char* name) {
        if (clips.interrupted || clips.blending || clips.leaves.size() != 1) return false;
        const auto& c = clips.leaves.front();
        return c.name == name && c.path == 2 && !c.wrap && c.frames == 91 && c.fps == 30 &&
            c.weight >= .999f && c.fraction == -1 && std::abs(c.rate - 1.516667f) < .0001f &&
            c.scales[0] == 1 && c.scales[1] == 1 && c.scales[2] == 1 &&
            c.start >= h.start && c.start - h.start <= 2000 &&
            c.lastEventFrame >= (entering ? 0 : 4) && c.lastEventFrame < 89;
    };
    if (!valid(*h.clips, "md6/player/human/base/motion/core/energy/gauss_rifle/destroyer_charge.md6anim") ||
        !valid(*b.model, "md6/objects/weapons/energy/gauss_rifle/motion/player/human/base/core/destroyer_charge.md6anim"))
        return false;
    const auto& hand = h.clips->leaves.front();
    const auto& item = b.model->leaves.front();
    return hand.start == item.start && hand.rate == item.rate && hand.lastEventFrame == item.lastEventFrame;
}

// Wait for the engine to construct both native leaves. With empty storage
// it builds the event itself. With existing storage require an exact match
// to the pre-entry payload before including progress and event in the seek.
inline bool joiningWindup(const HandPhase& saved, const BladeCharge& target,
    const HandPhase& live, const BladeCharge& current, int64_t anchor,
    const PriorActionEvent* previous = nullptr) {
    if (!anchor || !windupSample(saved, target) || !windupSample(live, current, true) ||
        saved.sampled > anchor || anchor >= live.sampled || live.sampled - anchor > 150000 ||
        live.start < anchor || current.start < anchor || live.held != saved.held ||
        current.duration >= target.duration ||
        target.duration + live.sampled - anchor >= target.nominal ||
        (!target.values.empty() && (target.values.size() != 10 || target.trigger <= 0 ||
            target.trigger > target.percent))) return false;
    if ((!current.values.empty() || current.trigger != 0) &&
        !canRestoreActionEvent(previous, current.token, current.percent, current.trigger, current.values,
            target.percent, target.trigger, target.values)) return false;
    const auto& from = live.clips->leaves.front();
    const auto& to = saved.clips->leaves.front();
    return from.rate == to.rate && from.lastEventFrame <= to.lastEventFrame;
}

// Classify an interrupted action by its declaration, not a list of
// recoil/reload node numbers. Both nodes must belong to this exact weapon
// subweb. A script, a different weapon or a pending selection stays untouched.
inline bool staleChargeAction(const HandPhase& live, const HandPhase& saved, int64_t tick) {
    return live.held && live.held == saved.held && !live.switching && !live.queued &&
        live.sampled == tick && live.updated == tick && live.node >= 0 &&
        live.node != saved.node && live.node != saved.previous && saved.node == 138;
}

struct WindupEdit {
    uintptr_t at = 0;
    int64_t before = 0, after = 0;
    size_t width = 0;
};

struct WindupPlan {
    std::vector<WindupEdit> edits;
    int priorEvents = 0;
    // Borrowed only for the guarded application within this callback.
    uintptr_t eventOwner = 0, eventList = 0;
    int eventCapacity = 0;

    template<class T>
    void add(uintptr_t at, T before, T after) {
        static_assert(sizeof(T) == 4 || sizeof(T) == 8);
        if (before == after) return;
        WindupEdit x{at, 0, 0, sizeof(T)};
        std::memcpy(&x.before, &before, sizeof(T));
        std::memcpy(&x.after, &after, sizeof(T));
        edits.push_back(x);
    }
};

inline bool seekableWindup(const HandPhase& saved, const BladeCharge& target,
    const HandPhase& live, const BladeCharge& current) {
    if (!windupSample(saved, target) || !windupSample(live, current) ||
        saved.sampled > live.sampled || saved.held != live.held ||
        target.nominal != current.nominal ||
        target.values.size() > current.values.size() ||
        (!target.values.empty() && target.values.size() != 10) ||
        (!current.values.empty() && current.values.size() != 10)) return false;
    const auto& s = saved.clips->leaves.front();
    const auto& l = live.clips->leaves.front();
    if (s.rate != l.rate) return false;
    const auto savedAge = saved.sampled - s.start;
    const auto liveAge = live.sampled - l.start;
    if (target.duration < current.duration)
        return saved.elapsed() < live.elapsed() && s.lastEventFrame <= l.lastEventFrame && savedAge < liveAge;
    // The interruptible marker has fired on both sides. Only seek ahead
    // after the engine has populated both threshold lists. The item samples
    // its next event interval from the new clock, not the old frame.
    return target.duration > current.duration && saved.elapsed() > live.elapsed() &&
        s.lastEventFrame >= l.lastEventFrame && savedAge > liveAge &&
        target.values.size() == 10 && current.values.size() == 10 &&
        target.trigger > 0 && current.trigger > 0 &&
        target.trigger <= target.percent && current.trigger <= current.percent;
}

// Let the current route finish at its own terminal frame. Both hands
// and item must already be in the mod, with the charge threshold crossed.
// Only a matching held-loop sample can be rebound after the natural edge.
inline bool finishableWindup(const HandPhase& saved, const BladeCharge& target,
    const HandPhase& live, const BladeCharge& current) {
    if (saved.node != 148 || saved.previous != 138 || saved.sampled > live.sampled ||
        saved.held != live.held || target.token != saved.held || !idle_detail::eligible(saved) ||
        !target.valid(saved.sampled) || target.mode != 1 || target.state != 3 || !target.playing || !target.fx ||
        target.percent != 1 || target.last != 1 || target.discharge || target.start < 0 ||
        target.values.size() != 10 || target.once != -1 || target.duration != target.nominal ||
        target.lastDuration != target.duration || saved.sampled - target.start < target.duration ||
        !target.model || target.model->leaves.size() != 1 || target.model->blending ||
        target.model->interrupted || !windupSample(live, current) ||
        current.nominal != target.nominal || current.values.size() != target.values.size() ||
        current.trigger <= 0 || target.trigger <= 0) return false;
    const auto& item = target.model->leaves.front();
    const auto& hand = saved.clips->leaves.front();
    return hand.name == "md6/player/human/base/motion/core/energy/gauss_rifle/destroyer_charge_idle.md6anim" &&
        item.name == "md6/objects/weapons/energy/gauss_rifle/motion/player/human/base/core/destroyer_charge_idle.md6anim" &&
        item.start == hand.start && item.wrap && item.rate == 1 && item.frames == hand.frames &&
        item.fps == hand.fps && item.lastEventFrame == hand.lastEventFrame;
}

template<class Memory, class Resolve>
std::optional<WindupPlan> planWindup(const Memory& memory, uintptr_t player, const HandPhase& saved,
    const BladeCharge& target, const HandPhase& live, const BladeCharge& current, Resolve resolve,
    int64_t anchor = 0, const PriorActionEvent* previous = nullptr) {
    const bool join = joiningWindup(saved, target, live, current, anchor, previous);
    const bool finish = finishableWindup(saved, target, live, current);
    if ((anchor ? !join : (!finish && !seekableWindup(saved, target, live, current))) || !idle_detail::pointer(player) ||
        player > UINTPTR_MAX - hands - 0x9200) return {};
    idle_detail::Reader<Memory, Resolve> r{memory, resolve};
    const auto h = player + hands, web = h + 0xfa8;
    uintptr_t w = 0, decl = 0, models = 0;
    int count = 0;
    if (!r.link(player + rightItem + 8, w) || !r.same(player + rightItem, live.held) ||
        !r.same(w + 0xb0, player) || !r.link(w + 0x3310 + 984 + 8, decl) ||
        !r.same(decl + 0x5d0, uint8_t{}) || !r.same(w + 0x19d0, 1) ||
        !r.same(web + 0x610, 0) || !r.same(web + 0x5ac, int16_t{140}) ||
        !r.same(web + 0x5ae, int16_t{138}) || !r.same(web + 0x5b0, int16_t{148}) ||
        !r.link(web + 0x3a0, models) || !memory.get(web + 0x3a8, count) || count < 4 || count > 64 ||
        !r.quietStack(h + 0x358, live.sampled, false)) return {};
    for (int i = 0; i < 11; ++i) if (!r.same(web + 0x6c4 + 16 * i, i == 1 ? 526 : -1)) return {};
    const auto c = w + 0x3140;
    int capacity = 0;
    uintptr_t values = 0;
    if (!r.same(c + 0x58, int64_t{-1}) || !r.same(c + 4, 2) || !r.same(c, current.count) ||
        !r.same(c + 0xc0, int(current.values.size())) || !memory.get(c + 0xc4, capacity) ||
        capacity < int(current.values.size()) || capacity > 4096 ||
        !memory.get(c + 0xb8, values) || (capacity && !idle_detail::pointer(values))) return {};

    WindupPlan plan;
    const auto delta = (join ? anchor : live.sampled) - saved.sampled;
    const auto nodeStart = finish ? live.sampled - target.duration : saved.start + delta;
    plan.add(web + 0x600, live.start, nodeStart);
    uintptr_t itemLeaf = 0, itemAnim = 0;
    for (unsigned index : {0u, 3u}) {
        const auto model = models + index * 128;
        const auto stack = h + (index ? 0x2a08 : 0x358);
        uintptr_t root = 0, tree = 0, a = 0, b = 0;
        if (!r.link(model, root) || !r.same(root + 12, uint8_t{}) ||
            !r.link(stack + 0x688, tree) || !r.belongs(root, tree) ||
            !r.same(model + 0x78, uint16_t{}) || !r.link(root + 16, a) || !r.link(root + 24, b) ||
            a == b || !r.same(a, root) || !r.same(b, root)) return {};
        const auto& src = index ? target.model->leaves.front() : saved.clips->leaves.front();
        const auto& dst = index ? current.model->leaves.front() : live.clips->leaves.front();
        for (auto leaf : {a, b}) {
            const bool background = index && leaf == b;
            uintptr_t animation = 0, data = 0;
            float weight = 0;
            const auto before = background ? live.start : dst.start;
            const auto after = finish || background ? nodeStart : src.start + delta;
            if (!r.same(leaf + 12, uint8_t{2}) || !r.link(leaf + 16, animation) ||
                !r.link(animation + 0x78, data) || !r.same(data + 18, uint16_t{30}) ||
                !r.same(data + 16, uint16_t(background ? 121 : 91)) ||
                !memory.get(leaf + 0x18, weight) ||
                !(leaf == a ? weight == dst.weight : weight >= 0 && weight <= .001f) ||
                !r.same(leaf + 0x1d, uint8_t(background)) ||
                !r.same(leaf + 0x30, 1.f) || !r.same(leaf + 0x34, 1.f) || !r.same(leaf + 0x38, 1.f) ||
                !r.same(leaf + 0x3c, -1.f) || !r.same(leaf + 0x40, background ? 1.f : dst.rate) ||
                !r.same(leaf + 0x44, -1) || !r.same(leaf + 0x58, uint16_t{}) ||
                !r.same(leaf + 0x50, int64_t(gameTimerTicksPerSecond)) || !r.same(leaf + 0x28, before))
                return {};
            const std::string name = resolve(animation);
            if (leaf == a) {
                if (name != dst.name || !r.same(leaf + 0x1e, dst.counter) ||
                    !r.same(leaf + 0x48, dst.lastEventFrame)) return {};
                if (index) { itemLeaf = leaf; itemAnim = animation; }
            } else if (name != (background ?
                "md6/objects/weapons/energy/gauss_rifle/motion/player/human/base/core/idle.md6anim" :
                "md6/player/human/base/motion/cover/energy/gauss_rifle/wall_destroyer_charge.md6anim")) return {};
            plan.add(leaf + 0x28, before, after);
        }
    }
    const auto item = h + 0x2a08, handler = item + 0x170;
    uintptr_t tracked = 0;
    int allocation = 0;
    if (!r.same(item + 0x690, int64_t{-1}) || !memory.get(handler, tracked) ||
        !memory.get(handler + 8, plan.priorEvents) || plan.priorEvents < (join ? 0 : 1) || plan.priorEvents > 4 ||
        !memory.get(handler + 12, allocation) || allocation < plan.priorEvents || allocation > 256 ||
        (allocation && !idle_detail::pointer(tracked)) ||
        !r.same(handler + 0x20, 0) || !r.same(handler + 0x38, 0) || !r.same(handler + 0x428, 0) ||
        !r.same(handler + 0x4b8, 0) || !r.same(handler + 0x4c0, live.sampled) ||
        !r.same(handler + 0x4c8, uint8_t{1})) return {};
    constexpr float markers[]{3, 23.3195f, 47.6177f, 82.2965f};
    unsigned seen = 0;
    for (int i = 0; i < plan.priorEvents; ++i) {
        const auto row = tracked + i * 48;
        float frame = 0;
        if (!r.same(row + 0x28, itemLeaf) || !r.same(row + 0x18, itemAnim) ||
            !r.same(row + 0x24, int16_t{}) || !r.same(row + 0x12, current.model->leaves.front().counter) ||
            !memory.get(row + 0x20, frame)) return {};
        unsigned j = 0;
        while (j < 4 && !(std::abs(frame - markers[j]) < .001f)) ++j;
        if (j == 4 || (seen & (1u << j)) || !r.same(row + 0x10, int16_t(j ? 179 : 438))) return {};
        seen |= 1u << j;
    }
    if (seen != (1u << plan.priorEvents) - 1 || !r.same(handler, tracked) ||
        !r.same(handler + 8, plan.priorEvents)) return {};

    plan.add(c + 0x48, current.start, target.start + delta);
    if (join && plan.edits.size() != 6) return {};
    if (!join || !current.values.empty()) {
        // Preserve the time elapsed since the load, including the native
        // graph setup. The saved event threshold is historical, not a clock.
        const auto duration = target.duration + (join ? live.sampled - anchor : 0);
        const auto progress = join ? float(duration) / target.nominal : target.percent;
        plan.add(c + 0x70, current.duration, duration);
        plan.add(c + 0x78, current.lastDuration, join ? duration : target.lastDuration);
        plan.add(c + 0x10, current.percent, progress);
        plan.add(c + 0x80, current.last, join ? progress : target.last);
        // Keep the live allocation. Never grow the list or replay its event.
        for (size_t i = 0; i < target.values.size(); ++i) {
            if (!r.same(values + 4 * i, current.values[i])) return {};
            plan.add(values + 4 * i, current.values[i], target.values[i]);
        }
        plan.add(c + 0xb0, current.trigger, target.trigger);
        plan.add(c + 0xc0, int(current.values.size()), int(target.values.size()));
        if (join) {
            plan.eventOwner = w;
            plan.eventList = values;
            plan.eventCapacity = capacity;
        }
    }
    if (!r.same(c + 0xc0, int(current.values.size())) || !r.same(c + 0xb0, current.trigger) ||
        !r.same(c + 0xb8, values) || !r.same(c + 0xc4, capacity) ||
        !r.same(web + 0x3a0, models) || !r.same(web + 0x4cc, live.node) ||
        !r.same(web + 0x7a0, live.sampled) || !r.same(player + rightItem + 8, w) ||
        !r.same(player + rightItem, live.held) || !r.same(h + 0x8850, uintptr_t{}) ||
        !r.same(h + 0x8860, uintptr_t{}) || !r.same(w + 0x19d0, 1)) return {};
    return plan;
}

template<size_t limit = 24, class Matches, class Exchange>
WriteResult applyWindup(const WindupPlan& plan, Matches matches, Exchange exchange) {
    if (plan.edits.empty() || plan.edits.size() > limit) return WriteResult::Refused;
    for (size_t i = 0; i < plan.edits.size(); ++i) {
        const auto& x = plan.edits[i];
        if ((x.width != 4 && x.width != 8) || !x.at || x.at % x.width || x.at > UINTPTR_MAX - x.width ||
            !matches(x, x.before)) return WriteResult::Refused;
        for (size_t j = 0; j < i; ++j) {
            const auto& y = plan.edits[j];
            if (x.at < y.at + y.width && y.at < x.at + x.width) return WriteResult::Refused;
        }
    }
    size_t written = 0;
    for (const auto& x : plan.edits) {
        if (!exchange(x, x.before, x.after)) break;
        ++written;
    }
    if (written == plan.edits.size() && std::all_of(plan.edits.begin(), plan.edits.end(),
        [&](const auto& x) { return matches(x, x.after); })) return WriteResult::Confirmed;
    if (!written) return WriteResult::Refused;
    bool ok = true;
    while (written) {
        const auto& x = plan.edits[--written];
        if (!exchange(x, x.after, x.before) || !matches(x, x.before)) ok = false;
    }
    return ok ? WriteResult::RolledBack : WriteResult::Uncertain;
}
}
