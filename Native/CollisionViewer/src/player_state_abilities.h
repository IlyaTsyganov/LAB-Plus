#pragma once

#include "game_timer_model.h"
#include <initializer_list>
#include <cstdint>
#include <optional>

// A normal movement sample can include a cooling-down dash. Active dash
// physics, queued attacks, upgrade definitions and the FSM stay engine-owned.
struct DashSnapshot {
    uint32_t token = 0;
    int pips = 0;
    float maximum = 0, current = 0, previous = 0;
    int64_t lastUpdate = 0, lastRegen = 0, delay = 0;
    int64_t pause = 0, remaining = 0;
    uint8_t paused = 0, refresh = 0, fromEmpty = 0, gainDisabled = 0;
    int64_t start = 0, control = 0, regenStart = 0, next = 0, lastDelay = 0;

    bool sameAbility(const DashSnapshot& other) const {
        return token == other.token && pips == other.pips && maximum == other.maximum;
    }

    bool valid(int64_t tick) const {
        constexpr int64_t limit = 3600LL * int64_t(gameTimerTicksPerSecond);
        if (pips < 1 || pips > 16 || !(maximum > 0 && maximum <= 10000 &&
            current >= 0 && current <= maximum && previous >= 0 && previous <= maximum) ||
            paused > 1 || refresh > 1 || fromEmpty > 1 || gainDisabled > 1 || pause < 0 || pause > limit ||
            remaining < 0 || remaining > pause || delay < 0 || delay > limit) return false;
        for (auto time : {lastUpdate, lastRegen, start, control, regenStart, next, lastDelay}) {
            if (time < -limit || time > tick + limit) return false;
        }
        return true;
    }

    template<class Move>
    void rebase(Move move) {
        move(lastUpdate);
        move(lastRegen);
        move(start);
        move(control);
        move(regenStart);
        move(next);
        move(lastDelay);
    }

    float barValue() const {
        if (!remaining || !pause) return current;
        return maximum - (maximum - current) * float(double(remaining) / double(pause));
    }
};

struct BloodPunchSnapshot {
    uint32_t token = 0;
    float charge = 0;
    bool upgraded = false;
    int64_t lastUsed = 0;

    bool valid(int64_t tick) const {
        constexpr int64_t limit = 3600LL * int64_t(gameTimerTicksPerSecond);
        return charge >= 0 && charge <= (upgraded ? 2.f : 1.f) &&
            lastUsed >= -limit && lastUsed <= tick + limit;
    }
};

struct CrucibleSnapshot {
    uint32_t token = 0;
    float current = 0, previous = 0, maximum = 0;
    int pips = 0;
    bool active = false;

    bool valid() const {
        return pips >= 1 && pips <= 16 && maximum == float(pips) &&
            current >= 0 && current <= maximum && previous >= 0 && previous <= maximum &&
            current == float(int(current)) && previous == float(int(previous));
    }
};

// A missing outer section means a pre-ability development slot. An absent
// entry inside a present section means the corresponding item was not owned.
struct PlayerAbilities {
    std::optional<DashSnapshot> dash;
    std::optional<BloodPunchSnapshot> punch;
    std::optional<CrucibleSnapshot> crucible;

    bool compatible(const PlayerAbilities& other) const {
        return dash.has_value() == other.dash.has_value() && punch.has_value() == other.punch.has_value() &&
            crucible.has_value() == other.crucible.has_value() &&
            (!crucible || (crucible->token == other.crucible->token && crucible->maximum == other.crucible->maximum &&
                crucible->pips == other.crucible->pips)) &&
            (!dash || dash->sameAbility(*other.dash)) &&
            (!punch || (punch->token == other.punch->token && punch->upgraded == other.punch->upgraded));
    }

    bool valid(int64_t tick) const {
        return (!dash || dash->valid(tick)) && (!punch || punch->valid(tick)) && (!crucible || crucible->valid());
    }
};
