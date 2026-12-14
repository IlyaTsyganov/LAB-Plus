#pragma once

#include "../src/player_state_loop.h"

template<class Expect>
void loopChecks(Expect expect) {
    using namespace player11;
    HandClip clip;
    clip.name = "loop";
    clip.path = 1;
    clip.ticksPerSecond = int64_t(gameTimerTicksPerSecond);
    clip.rate = clip.weight = 1;
    for (auto& scale : clip.scales) scale = 1;
    clip.lastEventFrame = 12;
    clip.frames = 33;
    clip.fps = 30;
    clip.wrap = 1;
    loop_detail::Rhythm rhythm;
    rhythm.points = {{5, 1, .1f}, {6, 1, 8.1f}, {7, 1, 16.1f}, {8, 1, 24.1f}};
    expect(rhythm.identify(clip), "verified periodic markers");
    MarkerTrack history;
    history.error.clear();
    history.rows = {{1, 5, 1, 0, .1f, 0, 34000}, {1, 6, 1, 0, 8.1f, 0, 300000}};
    constexpr int64_t sample = 400000, anchor = 3000000;
    const auto source = rhythm.prefix(clip, history, sample);
    expect(source && source->count == 2, "prefix ends at the last processed point");
    history.rows[1].loop = 1;
    expect(!rhythm.prefix(clip, history, sample), "mixed cycles cannot form a prefix");
    history.rows.pop_back();
    expect(!rhythm.prefix(clip, history, sample), "missing prior marker");
    auto live = clip;
    live.start = anchor;
    live.lastEventFrame = 7;
    history.rows = {{1, 5, 1, 0, .1f, anchor, anchor + 34000}};
    auto join = [&](int64_t elapsed) {
        return rhythm.canJoin(*source, clip, live, history, sample, anchor, anchor + elapsed);
    };
    expect(join(250000) && !join(160000) && !join(410000), "join between occurrences only");
    history.rows.front().id = 6;
    expect(!join(250000), "wrong occurrence");
    history.rows.clear();
    live.start = 0;
    auto first = [&](int64_t dt, int64_t next) {
        return rhythm.beforeFirst(*source, clip, live, history, sample, anchor, anchor + dt,
            sample + 166000, anchor + next);
    };
    const auto cached = first(180000, 166000);
    expect(cached && !join(250000) && !first(100000, 166000) && !first(240000, 166000) &&
        !first(180000, 167000), "cached branch requires the exact due time and an unconsumed occurrence");
    history.rows.push_back({1, 5, 1, 3, .1f, 0, anchor});
    expect(!first(180000, 166000), "already issued marker cannot be armed again");
    history.rows.front() = {1, 7, 1, 0, 16.1f, 0, 570000};
    const auto joined = rhythm.nextDeadline(*source, live, history.rows.front(), 836666, 566000, 610000);
    expect(joined && std::abs(*joined - 832656) < 20 &&
        !rhythm.nextDeadline(*source, live, history.rows.front(), 980000, 566000, 610000) &&
        !rhythm.nextDeadline(*source, live, history.rows.front(), 836666, 566000, 820000),
        "only a matching native interval can rebase an outstanding deadline");
    live.start = 0;
    live.lastEventFrame = 26;
    history.rows = {{1, 7, 1, 2, 16.1f, 0, 2700000}, {1, 8, 1, 2, 24.1f, 0, 2970000}};
    const auto wrapped = rhythm.prefix(live, history, 3000000);
    expect(wrapped && wrapped->count == 4 &&
        std::abs(rhythm.nextPoint(*wrapped, live, 3000000) - 96.1) < .001,
        "an attached suffix can reach the next wrap");
    history.rows.front().loop = 1;
    expect(!rhythm.prefix(live, history, 3000000), "retained records from an older loop");
    auto wrong = rhythm;
    wrong.points[2].id = 5;
    expect(!wrong.identify(clip) && !wrong.signature, "repeated marker id");
    wrong = rhythm;
    wrong.points[2].number = 2;
    expect(!wrong.identify(clip), "different event type");
    rhythm.points[2].frame += .1f;
    expect(!rhythm.identify(clip), "uneven marker period");
}
