#pragma once

#include "enemy_telemetry_model.h"
#include <algorithm>
#include <cmath>
#include <string_view>

// Retail 1.1 suspended AI keeps positive HP and valid bounds so that
// the same entity can resume. Neither zero think flags nor a temporarily
// hidden sync participant is sufficient evidence of suspension on its own.
inline bool enemyBarSuspended(int32_t think, uint8_t flags) {
    return !think && (flags & 13) == 9;
}

static float enemyBarExtraHeight(std::string_view family) {
    if (family == "tyrant" || family == "tyrant_anim") {
        return 1.7f;
    }
    if (family == "archvile") {
        return 1.5f;
    }
    if (family == "revenant") {
        return .7f;
    }
    if (family == "khan_maykr") {
        return .75f;
    }
    if (family == "whiplash" || family == "whiplash_base" || family == "whiplash_spectre") {
        return .75f;
    }
    if (family == "mancubus_fire" || family == "mancubus_goo" || family == "mancubus_base") {
        return .8f;
    }
    if (family == "baron" || family.compare(0, 6, "baron_") == 0) {
        return 1.05f;
    }
    return 0;
}

static bool applyEnemyDarkLordPhaseHealth(EnemyTelemetryRow& row) {
    if (!row.maximumKnown || !std::isfinite(row.maximum) || row.maximum <= 0 ||
        !std::isfinite(row.health) || row.health < 0) {
        return false;
    }
    // The Dark Lord's HUD shows a full phase when the meter is reset.
    // During the phase the actor's health field is used as an inverted meter.
    // PAIN_STAGGER forces the displayed HP to zero before the phase finisher.
    if (row.health != row.maximum) {
        if (row.painReaction < 0) {
            return false;
        }
        row.health = row.painReaction == 16 ? 0 : std::clamp(row.maximum - row.health, 0.0, row.maximum);
    }
    row.showEmpty = true;
    return true;
}
