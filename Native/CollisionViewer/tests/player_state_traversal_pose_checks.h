#pragma once

#include "../src/player_state_traversal_pose.h"
#include "../src/player_state_traversal_blend.h"
#include "player_state_idle_checks.h"
#include <cstring>
#include <stdexcept>

inline void traversalPoseChecks() {
    using namespace player11;
    using namespace player11::traversal;
    auto check = [](bool ok, const char* message) {
        if (!ok) throw std::runtime_error(message);
    };
    constexpr uintptr_t player = 0x1000, hand = player + hands, web = hand + 0xfa8;
    constexpr uintptr_t models = 0x20000, visible = 0x21000, inventory = 0x22000;
    constexpr uintptr_t render = 0x23000, joint = 0x24000, decl = 0x25000;
    constexpr uintptr_t root = 0x26000, left = 0x27000, right = 0x28000;
    constexpr uintptr_t entries = 0x29000, marker = 0x2a000, record = 0x2b000;
    constexpr uintptr_t handler = hand + 0x358 + 0x170;
    constexpr int64_t source = 1000000, now = 5000000;
    idle_fixture::Image m;
    auto resolve = [=](uintptr_t anim) {
        return anim == left + 0x100 ? "first.motion" : anim == right + 0x100 ? "second.motion" : "";
    };
    m.put(hand + 0x338, player);
    m.put(hand + 0x350, render);
    m.put(render + 0x4c0, joint);
    m.put(joint, decl);
    m.put(web + 0x888, hand);
    m.put(hand + 0x2988 + 8, inventory);
    m.put(player + rightItem, uint32_t{315});
    m.put(player + rightItem + 8, visible);
    m.put(visible + 0xb0, player);
    m.put(visible + 0x38, inventory);
    m.put(models, root);
    m.put(root + 0x10, left);
    m.put(root + 0x18, right);
    m.put(root + 0x28, int64_t{-1});
    m.put(root + 0x30, int64_t{-1});
    m.put(left, root);
    m.put(right, root);

    auto sample = [&](int64_t tick, int64_t age, float weight, uint8_t counter) {
        m.web(web, models, 1, 17, tick, age);
        m.put(web + 0x6c4 + 16 * 2, 87);
        m.stack(hand + 0x358, root, tick);
        m.put(hand + 0xf98, tick);
        m.leaf(left, tick - age + 600, 16, float(idle_detail::frame(age - 600, 16, 30, false)), weight);
        m.leaf(right, tick - age - 900, 5, float(idle_detail::frame(age + 900, 5, 30, false)), 1 - weight);
        m.put(left + 0x1d, uint8_t{});
        m.put(right + 0x1d, uint8_t{});
        m.put(left + 0x1e, counter);

        PlayerState s;
        s.life.player = player;
        s.tick = tick;
        auto& f = s.traversal.emplace();
        f.phases[Bar] = Phase{3, 3, 3, -1};
        f.bar.trigger = 821;
        f.bar.serial = tick - age;
        f.bar.origin = {3, 4, 5};
        s.handPhase = sampleHandPhase(m, player, tick);
        check(bool(s.handPhase), "traversal hands fixture");
        auto& h = *s.handPhase;
        h.clips = sampleHandClips(m, player, tick, resolve);
        h.route = sampleRoute(m, web, h.node, h.start, tick);
        check(h.clips && h.route && h.valid(tick), "traversal route and visible clips");
        model_clock_detail::Reader<idle_fixture::Image, decltype(resolve)> reader{m, resolve};
        std::vector<model_clock_detail::Leaf> leaves;
        check(reader.walk(root, 1, s.moduleAction.emplace().clocks.hands, leaves), "all hands leaves");
        return s;
    };
    auto saved = sample(source, 270000, 1.f, 19);
    auto live = sample(now, 142000, .65f, 52);
    {
        auto incoming = live;
        incoming.handPhase->clips->blending = 1;
        auto outgoing = incoming;
        auto& current = *outgoing.handPhase;
        current.clips->leaves.front().weight = .4f;
        current.clips->leaves.back().weight = .6f;
        check(sameHandBlend(incoming, outgoing), "ongoing mix with unchanged clip origins");
        current.clips->interrupted = 1;
        check(!sameHandBlend(incoming, outgoing), "interrupted blend");
        current.clips->interrupted = 0;
        ++current.clips->leaves.back().counter;
        check(!sameHandBlend(incoming, outgoing), "recycled blend leaf");
        --current.clips->leaves.back().counter;
        ++current.start;
        check(!sameHandBlend(incoming, outgoing), "another visit to the same node");
        --current.start;
        current.queued = true;
        check(!sameHandBlend(incoming, outgoing), "queued switch during a mix");
    }
    auto list = [&](uintptr_t at, uintptr_t data) {
        m.put(at, data);
        m.put(at + 8, 1);
        m.put(at + 12, 1);
    };
    list(decl + 0x298, entries);
    m.put(entries, left + 0x300);
    list(entries + 8, marker);
    m.put(marker + 0x34, 2.f);
    m.put(marker + 0x38, int16_t{423});
    m.put(marker + 0x40, uint32_t{51});
    list(handler, record);
    m.put(record + 0x10, int16_t{423});
    m.put(record + 0x12, uint8_t{52});
    m.put(record + 0x14, uint32_t{51});
    m.put(record + 0x18, left + 0x100);
    m.put(record + 0x20, 2.f);
    m.put(record + 0x28, left);

    {
        model_clock_detail::Reader<idle_fixture::Image, decltype(resolve)> reader{m, resolve};
        check(blend::ownedOutgoing(root, 0) && blend::ownedOutgoing(root, root) &&
            !blend::ownedOutgoing(root, right) && !blend::ownedOutgoing(0, 0), "outgoing parent ownership");
        blend::Binding bound;
        bound.decl = decl;
        bound.stack = hand + 0x358;
        bound.delivered = 1;
        bound.sample = now;
        check(reader.walk(root, 1, bound.clips, bound.leaves), "binding with marker");
        m.put(handler + 0x20, 1);
        m.put(record + 8, now);
        check(blend::receipts(reader, bound, bound.clips), "capture after delivery on this exact tick");
        m.put(record + 8, now - 1);
        check(!blend::receipts(reader, bound, bound.clips), "stale receipt");
        m.put(handler + 0x20, 0);
        bound.delivered = 0;
        check(blend::receipts(reader, bound, bound.clips), "settled event");
        auto rewind = bound.clips;
        rewind.front().lastEventFrame = 1;
        check(!blend::receipts(reader, bound, rewind), "cannot un-fire an event");
        m.put(record + 8, now + 1);
        check(!blend::receipts(reader, bound, bound.clips), "future receipt");
        m.put(record + 8, int64_t{});
        bound.mix = {now - 800000, .35f, 10.f, 8};
        Frame early;
        early.handBlend = HandBlend{source - 500000, .25f, 10.f, 8};
        early.handTree = saved.moduleAction->clocks.hands;
        early.handTree.front().weight = .75f;
        early.handTree.back().weight = .25f;
        std::vector<HandClip> projected;
        std::vector<uint8_t> generation;
        for (const auto& clip : bound.clips) generation.push_back(clip.counter);
        auto project = [&]() {
            return blend::projectClips(early, bound, source, now, now - 5000, projected, &generation);
        };
        check(blend::projectClips(early, bound, source, now, now, projected) != nullptr,
            "direct seek cannot borrow counters");
        check(!project() && std::abs(projected.back().weight - .300002f) < .00001f &&
            std::abs(projected.front().weight - .699998f) < .00001f &&
            projected.front().start == now - 274400 && projected.front().counter == 52 &&
            early.handTree.front().counter == 19 && early.handTree.front().weight == .75f,
            "re-entry uses live generations and projects both subtrees without changing the slot");
        check(!blend::loopingOrigin(early), "non-looping predecessor cannot be reset");
        early.handTree.front().wrap = 1;
        check(blend::loopingOrigin(early), "looping outgoing layer");
        early.handTree.front().wrap = 0;
        ++generation.front();
        check(project() != nullptr, "recycled after commit");
        --generation.front();
        bound.mix.rate = 20;
        check(project() != nullptr, "another blend rate");
        bound.mix.rate = 10;
        bound.clips.front().weight -= .01f;
        check(project() != nullptr, "different nested contribution");
        bound.clips.front().weight = .65f;
        std::swap(bound.clips.front(), bound.clips.back());
        check(project() != nullptr && blend::project(*early.handBlend, 150000) == 1.f &&
            !blend::incoming(16) && blend::incoming(7), "ordered leaves and saturated mix");
    }

    GraphType unknown;
    GraphLookup lookup = [&](const std::string&) -> const GraphType& { return unknown; };
    auto run = [&](int64_t anchor) {
        PosePlan result;
        result.handsStatus = pose_detail::handTrack(m, player, saved, live, anchor, resolve, result);
        result.bodyStatus = pose_detail::bodyTrack(m, lookup, player, saved, live, anchor, resolve, result);
        return result;
    };
    const auto before = m.bytes;
    auto plan = run(now);
    check(plan.handsReady && !plan.bodyReady && plan.edits.size() == 4 && before == m.bytes,
        "an unavailable body and item do not discard the hands plan or mutate memory");
    check(plan.edits[0].at == web + 0x600 && plan.edits[0].after == now - 270000 &&
        plan.edits[1].at == left + 0x28 && plan.edits[1].after == now - 269400 &&
        plan.edits[2].at == left + 0x48 && plan.edits[2].width == sizeof(float) &&
        plan.edits[3].at == right + 0x28 && plan.edits[3].after == now - 270900,
        "independent origins, no writes to generation, blend weights or live records");
    float frame = 0;
    std::memcpy(&frame, &plan.edits[2].after, sizeof(frame));
    check(frame == 8.f, "advance past no marker");
    auto delayed = run(now - 40000);
    check(delayed.handsReady && delayed.edits.front().after == now - 310000, "project elapsed live ticks");
    std::memcpy(&frame, &delayed.edits[2].after, sizeof(frame));
    check(frame == 9.f, "project the event cursor with the leaf");

    auto& a = *saved.traversal;
    auto& b = *live.traversal;
    check(pose_detail::bound(a, b), "same trigger with a fresh engine stamp");
    auto other = b;
    other.phases[Bar].reset();
    other.phases[Ledge] = Phase{1, 1, -1, -1};
    check(!pose_detail::bound(a, other), "a shared node must not pair ledge and swing");
    ++b.bar.trigger;
    auto detached = planPose(m, lookup, player, saved, live, now, resolve);
    check(!std::strcmp(detached.handsStatus, "attachment") && detached.edits.empty(), "foreign bar");
    --b.bar.trigger;
    check(planPose(m, lookup, player, saved, live, now + 1, resolve).edits.empty(), "future anchor");
    check(planPose(m, lookup, player, saved, live, now, resolve).edits.empty(), "unverified layout");
    b.phases[Bar]->next++;
    check(!pose_detail::bound(a, b), "pending mechanic transition");
    b.phases[Bar]->next--;

    auto dormant = [](const HandPhase& h) {
        Body body{h.node, h.start, h.updated, h.route, h.clips};
        for (auto& c : body.clips->leaves) {
            c.ticksPerSecond = 0;
            c.lastEventFrame = -1;
        }
        return body;
    };
    a.body = dormant(*saved.handPhase);
    b.body = dormant(*live.handPhase);
    auto sleeping = run(now);
    check(sleeping.handsReady && !sleeping.bodyReady && !std::strcmp(sleeping.bodyStatus, "observed.dormant"),
        "preserve a zero-rate body web without blocking hands");

    auto reject = [&](uintptr_t at, auto replacement, const char* reason) {
        decltype(replacement) prior{};
        check(m.get(at, prior), "traversal fixture address");
        m.put(at, replacement);
        const auto result = run(now);
        check(!result.handsReady && result.edits.empty(), reason);
        m.put(at, prior);
    };
    reject(root + 0x28, int64_t{1}, "branch playback override");
    reject(right + 0x44, 1, "synchronized hidden branch");
    reject(models + 0x78, uint8_t{1}, "entry blend still active");
    reject(visible + 0xb0, hand, "foreign owner");
    reject(left + 0x1e, uint8_t{19}, "live generation changed");
    reject(record + 0x12, uint8_t{19}, "stale marker generation");
    reject(web + 0x6c4 + 16 * 2, 88, "route changed after capture");
    reject(handler + 0x428, 1, "critical event in progress");
    reject(marker + 0x34, 6.f, "do not bypass an event");
    reject(marker + 0x3a, int16_t{1}, "duration event");
    ++saved.moduleAction->clocks.hands.back().fps;
    check(run(now).edits.empty(), "silent sibling changed");
    --saved.moduleAction->clocks.hands.back().fps;
    auto complete = saved.moduleAction->clocks.hands;
    saved.moduleAction.reset();
    check(run(now).edits.empty(), "cannot guess an unrecorded clock");
    saved.traversal->handTree = std::move(complete);
    check(run(now).handsReady, "hands retain silent clocks without an active item action");
    ++saved.traversal->handTree.back().frames;
    check(run(now).edits.empty(), "stale silent traversal sibling");

    saved = sample(source, 144000, .4f, 31);
    live = sample(now, 280000, .7f, 52);
    check(run(now).handsReady, "rewind within the live marker interval");
    m.put(marker + 0x34, 6.f);
    m.put(record + 0x20, 6.f);
    check(run(now).edits.empty() && run(now - 90000).edits.empty(), "never rewind through a tracked marker");
}
