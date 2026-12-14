#pragma once

#include "player_state_marker_history.h"

namespace player11::loop_detail {
// A running item can restart in a fresh loop or retain the old instance.
// Read the declaration of this live owner, then account for the markers
// already consumed on both sides. No handler list is changed or dispatched.
struct Point {
    uint32_t id = 0;
    int16_t number = -1;
    float frame = -1;
};

struct Rhythm {
    std::vector<Point> points;
    uint64_t signature = 0;

    bool identify(const HandClip& clip) {
        signature = 0;
        if (clip.frames < 3 || !clip.wrap || !clip.fps || clip.fraction != -1 ||
            clip.scales[0] != 1 || clip.scales[1] != 1 || clip.scales[2] != 1 ||
            points.size() < 2 || points.size() > 32 || (clip.frames - 1) % points.size()) return false;
        const auto period = (clip.frames - 1) / points.size();
        uint64_t hash = 1469598103934665603ull;
        auto feed = [&](uint32_t word) { hash = (hash ^ word) * 1099511628211ull; };
        for (size_t j = 0; j < points.size(); ++j) {
            const auto& p = points[j];
            if (p.id == UINT32_MAX || p.number < 0 || p.number != points.front().number ||
                !(p.frame >= 0 && p.frame < clip.frames - 1) ||
                std::abs(p.frame - (points.front().frame + float(j * period))) > .0001f) return false;
            for (size_t k = 0; k < j; ++k) if (points[k].id == p.id) return false;
            uint32_t frame = 0;
            std::memcpy(&frame, &p.frame, sizeof(frame));
            feed(p.id);
            feed(uint32_t(p.number));
            feed(frame);
        }
        signature = hash;
        return signature != 0;
    }

    bool known(const TrackedMarker& row, const HandClip& leaf) const {
        return row.path == leaf.path && row.start == leaf.start &&
            std::any_of(points.begin(), points.end(), [&](const Point& p) {
                return p.id == row.id && p.number == row.number && p.frame == row.frame;
            });
    }

    double position(const HandClip& clip, int64_t tick) const {
        return double(tick - clip.start) * clip.rate * clip.fps / gameTimerTicksPerSecond;
    }

    // The handler discards old cycles and can attach mid-cycle. Its
    // retained records must be an unbroken suffix ending at the cursor.
    std::optional<LoopPrefix> prefix(const HandClip& clip, const MarkerTrack& trace, int64_t tick) const {
        if (!trace.error.empty() || !signature || trace.rows.empty() || trace.rows.size() > points.size() ||
            !clip.valid(tick) || clip.lastEventFrame < 0 || clip.lastEventFrame >= clip.frames - 1)
            return {};
        const auto period = clip.frames - 1;
        const auto cycle = std::floor(position(clip, tick) / period);
        if (cycle > INT16_MAX || std::abs(position(clip, tick) - cycle * period - clip.lastEventFrame) > 1.1)
            return {};
        size_t count = 0;
        while (count < points.size() && points[count].frame <= clip.lastEventFrame) ++count;
        if (trace.rows.size() > count || (!cycle && trace.rows.size() != count)) return {};
        const auto first = count - trace.rows.size();
        for (size_t j = 0; j < trace.rows.size(); ++j) {
            const auto& row = trace.rows[j];
            if (row.loop != cycle || !known(row, clip) || row.id != points[first + j].id ||
                row.triggered > tick || row.triggered < clip.start ||
                (j && row.triggered < trace.rows[j - 1].triggered)) return {};
        }
        return LoopPrefix{signature, uint8_t(count)};
    }

    double nextPoint(const LoopPrefix& source, const HandClip& clip, int64_t sample) const {
        const auto period = clip.frames - 1;
        const auto cycle = std::floor(position(clip, sample) / period);
        return (cycle + (source.count == points.size())) * period + points[source.count % points.size()].frame;
    }

    bool atCursor(const LoopPrefix& source, const HandClip& clip) const {
        return signature && signature == source.signature && source.count && source.count <= points.size() &&
            clip.lastEventFrame >= points[source.count - 1].frame &&
            (source.count == points.size() || clip.lastEventFrame < points[source.count].frame);
    }

    // A cached leaf can start out several cycles ahead, with the new
    // handler still empty. The attack has been accepted but its next
    // marker has not fired. Land in the preceding integer frame only
    // when the original deadline identifies this exact occurrence.
    std::optional<int64_t> beforeFirst(const LoopPrefix& source, const HandClip& saved,
        const HandClip& live, const MarkerTrack& trace, int64_t sample, int64_t anchor, int64_t now,
        int64_t due, int64_t currentDue) const {
        if (!atCursor(source, saved) ||
            !trace.error.empty() || !trace.rows.empty() || !saved.valid(sample) || !live.valid(now) ||
            !model_clock_detail::compatible(saved, live) || !live.wrap || live.lastEventFrame < 0 ||
            sample > anchor || now <= anchor ||
            due < sample || due - sample > now - anchor || currentDue - anchor != due - sample) return {};
        const auto frame = nextPoint(source, saved, sample);
        const double step = gameTimerTicksPerSecond / (double(saved.rate) * saved.fps);
        const auto before = std::floor(double(frame));
        const auto elapsed = double(due - saved.start) / step;
        // Exact integer markers can straddle inclusive interval ends.
        if (frame == before || std::abs(elapsed - (before + 1)) > 1 ||
            (now - currentDue) / step > 2 || step * before > now) return {};
        const auto start = now - int64_t(before * step);
        if (start < saved.start) return {};
        return start - saved.start;
    }

    std::optional<int64_t> nextDeadline(const LoopPrefix& source, const HandClip& live,
        const TrackedMarker& row, int64_t due, int64_t expected, int64_t now) const {
        if (!signature || signature != source.signature || !source.count || source.count > points.size() ||
            !live.valid(now) || !known(row, live) || row.loop < 0 || row.id != points[source.count % points.size()].id ||
            row.loop != std::floor(position(live, row.triggered) / (live.frames - 1)) ||
            row.triggered < live.start || row.triggered > now || due <= now || expected < 0) return {};
        const auto step = gameTimerTicksPerSecond / (double(live.rate) * live.fps);
        const auto interval = step * (live.frames - 1) / points.size();
        if (!(interval >= 1 && interval <= gameTimerTicksPerSecond * 3600)) return {};
        const auto period = int64_t(std::llround(interval));
        if (std::abs(double(due - row.triggered) - period) > step ||
            std::abs(double(row.triggered - expected)) > 3 * step ||
            expected > INT64_MAX - period || expected + period - now < step) return {};
        return expected + period;
    }

    bool canJoin(const LoopPrefix& source, const HandClip& saved, const HandClip& live,
        const MarkerTrack& trace, int64_t sample, int64_t anchor, int64_t now) const {
        if (!atCursor(source, saved) ||
            !trace.error.empty() || sample > anchor || now <= anchor || !saved.valid(sample) ||
            !live.valid(now) || !model_clock_detail::compatible(saved, live) ||
            live.lastEventFrame < 0 ||
            !live.wrap || trace.rows.empty()) return false;
        size_t elapsed = 0;
        for (const auto& row : trace.rows) {
            if (!known(row, live) || row.triggered > now || row.triggered < live.start) return false;
            if (row.triggered >= anchor) ++elapsed;
        }
        // Only the first new occurrence can be paired. Do not infer
        // a missing action or join on the frame of a notification.
        if (elapsed != 1) return false;
        const double frame = double((sample - saved.start) + (now - anchor)) *
            saved.rate * saved.fps / gameTimerTicksPerSecond;
        const auto point = nextPoint(source, saved, sample);
        const auto next = point + (saved.frames - 1) / points.size();
        return frame >= point + 1 && frame < next - 1;
    }
};

inline bool quiet(const MarkerTrack& t) {
    return t.error.empty() && !t.queued && !t.scoped && !t.critical;
}

template<class Reader>
bool readPoints(const Reader& reader, uintptr_t decl, uintptr_t key, Rhythm& out) {
    const auto& m = reader.memory;
    auto& r = reader.r;
    for (unsigned depth = 0; decl && depth < 16; ++depth) {
        uintptr_t list = 0;
        int n = 0;
        if (!idle_detail::pointer(decl) || !reader.list(decl + 0x298, list, n, 2048)) return false;
        for (int j = 0; j < n; ++j) {
            const auto entry = list + 32 * j;
            uintptr_t name = 0;
            if (!m.get(entry, name) || !name) return false;
            if (name != key) continue;
            uintptr_t rows = 0;
            int count = 0;
            if (!reader.list(entry + 8, rows, count, 32) || (count && !out.points.empty())) return false;
            for (int k = 0; k < count; ++k) {
                const auto row = rows + k * 88;
                Point point;
                if (!r.same(row, uint16_t{}) || !r.same(row + 0x28, 0) || !r.same(row + 0x2c, 0.f) ||
                    !r.same(row + 0x30, 0.f) || !r.same(row + 0x3a, int16_t{}) ||
                    !r.same(row + 0x3c, int16_t{}) || !r.same(row + 0x50, int16_t{}) ||
                    !r.same(row + 0x53, uint8_t{}) || !m.get(row + 0x38, point.number) ||
                    !m.get(row + 0x40, point.id) || !m.get(row + 0x34, point.frame)) return false;
                out.points.push_back(point);
            }
        }
        if (!m.get(decl + 0xb8, decl)) return false;
    }
    return !decl;
}

struct Sample {
    Rhythm rhythm;
    MarkerHistory history;
    ModelClockPlan edits;
    HandClip item;
};

template<class Memory, class Resolve>
std::optional<Sample> inspect(const Memory& raw, uintptr_t player, const GraphLookup& lookup,
    const HandPhase& h, const ModelClocks& saved, int64_t delta, Resolve resolve, const char*& why,
    bool capturing = false) {
    why = "pose";
    if (!model_clock_detail::ready(h, capturing) || saved.item.size() != 1 || !saved.item.front().wrap ||
        !h.itemEvents.ignoreEventTime || saved.item.front().weight != 1) return {};
    why = "layout";
    if (!hudField(lookup, "idMD6AnimEvent", "args", "idVarArgs < 5 >", 0, 40) ||
        !hudField(lookup, "idVarArgs < 5 >", "numArgs", "unsigned short", 0, 2) ||
        !hudField(lookup, "idMD6AnimEvent", "numCachedJoints", "short", 0x50, 2) ||
        !hudField(lookup, "idMD6AnimEvent", "skipAnimBlendValue", "float", 0x2c, 4) ||
        !hudField(lookup, "idMD6AnimEvent", "skipAnimTotalWeight", "float", 0x30, 4)) return {};
    Sample result;
    result.history = observeMarkerHistory(raw, player, lookup, h, resolve);
    const auto& history = result.history;
    why = "history";
    const auto& itemTrack = history.itemTrack;
    const bool consumed = capturing && h.itemEvents.cursor == 1 && itemTrack.error.empty() &&
        itemTrack.queued == 1 && !itemTrack.scoped && !itemTrack.critical &&
        !itemTrack.rows.empty() && itemTrack.rows.back().triggered == h.sampled;
    if (!quiet(history.handsTrack) || (!quiet(itemTrack) && !consumed) || !history.handsTrack.rows.empty() ||
        (!history.itemTrack.rows.empty() && history.itemTrack.clips.size() != 1) ||
        history.node != h.node || history.held != h.held) return {};
    StateObservation<Memory> memory{raw, {}};
    model_clock_detail::Reader<StateObservation<Memory>, Resolve> reader{memory, resolve};
    auto& r = reader.r;
    const auto hand = player + hands, web = hand + 0xfa8, item = hand + 0x2988;
    uintptr_t models = 0, render = 0, joint = 0, handsDecl = 0;
    int count = 0;
    why = "owner";
    if (!r.same(player + rightItem, h.held) || !r.same(hand + 0x338, player) || !r.same(web + 0x888, hand) ||
        !r.same(web + 0x4cc, h.node) || !r.same(web + 0x600, h.start) || !r.same(web + 0x7a0, h.sampled) ||
        !r.same(hand + 0xf98, h.sampled) || !r.same(item + 0xcc0, h.sampled) ||
        !r.same(web + 0x380, 0) || !reader.list(web + 0x3a0, models, count, 64) || count < 2 ||
        !r.link(hand + 0x350, render) || !r.link(render + 0x4c0, joint) || !r.link(joint, handsDecl)) return {};
    auto model = [&](uintptr_t at, uintptr_t decl, bool secondary, const auto& target, const HandClips& pose) {
        uintptr_t root = 0;
        std::vector<model_clock_detail::Leaf> leaves;
        std::vector<HandClip> clips;
        why = secondary ? "item.tree" : "hands.tree";
        if (!r.link(at, root) || !r.same(at + 0x78, uint16_t{}) || !reader.walk(root, 1, clips, leaves) ||
            !reader.seekable || clips.size() != target.size() || !model_clock_detail::matchesPose(clips, pose))
            return false;
        std::vector<uintptr_t> keys;
        for (size_t j = 0; j < clips.size(); ++j) {
            const auto& c = clips[j];
            if (!model_clock_detail::compatible(c, target[j]) || c.lastEventFrame < 0 ||
                (!secondary && c.start != h.start)) return false;
            result.edits.clocks.push_back({leaves[j].node + 0x28, c.start, target[j].start + delta});
            keys.push_back(leaves[j].key);
        }
        why = secondary ? "item.points" : "hands.points";
        if (!secondary) return r.eventless(decl, keys);
        result.item = clips.front();
        if (!history.itemTrack.rows.empty()) {
            const auto& observed = history.itemTrack.clips.front();
            if (result.item.counter != observed.counter || observed.start != result.item.start ||
                !model_clock_detail::compatible(observed, result.item)) return false;
        }
        return readPoints(reader, decl, keys.front(), result.rhythm) && result.rhythm.identify(result.item);
    };
    if (!model(models, handsDecl, false, saved.hands, *h.clips) ||
        !r.visitItemModel(web, count, item, [&](int i, uintptr_t md6) {
            return model(models + 128 * i, md6, true, saved.item, *h.itemClips);
        })) return {};
    why = "changed";
    if (!memory.unchanged()) return {};
    why = "ready";
    return result;
}
}
