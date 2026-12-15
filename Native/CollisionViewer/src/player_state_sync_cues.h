#pragma once

#include "player_state_sync_frame.h"
#include "player_state_observation.h"
#include <cstdint>
#include <string>

namespace player11 {
// The declaration identity is obtained from the live game's event registry.
// A slot never grants permission to bypass an event by number or by name.
struct SyncCueDefinition {
    int32_t arguments = 0, kind = 0, flags = 0;
    std::string name, format, types, names;

    // Only on a newly created cast moving forward. These initial model
    // callbacks are not reversible and never authorize a regular seek.
    bool initializesModel() const {
        if (kind != 2 || flags != 4 || arguments != 2) return false;
        return (name == "ae_hideParticipant_ByIndex" && format == "4i" &&
                types == "idMD6Anim*;int;" && names == "anim;index;") ||
            (name == "ae_goreEnableByName" && format == "4s" &&
                types == "idMD6Anim*;char*;" && names == "anim;goreName;");
    }

    bool presentation() const {
        if (kind != 2 || flags != 4) return false;
        if (name == "ae_startFX")
            return arguments == 2 && format == "4i" && types == "idMD6Anim*;fxCondition_t;" &&
                names == "anim;condition;";
        if (name == "ae_playAIVO")
            return arguments == 3 && format == "4id" &&
                types == "idMD6Anim*;idDeclAIVoiceOver::aiVoiceOverCategory_t;idDeclAIVoiceOver*;" &&
                names == "anim;category;voiceOverDecl;";
        return false;
    }
};

// The caller has verified the reflected idEventDef and the game's indexed
// table. Read only the fields of the particular crossed declaration.
template<class Memory, class Text>
bool presentationCue(const Memory& memory, uintptr_t base, size_t span, uintptr_t table,
    int number, Text text, bool initial = false) {
    if (!base || base > UINTPTR_MAX - span || span < 4096 * 8 ||
        table < base || table - base > span - 4096 * 8 || number < 0 || number >= 4096) return false;
    StateObservation<Memory> observed{memory, {}};
    uintptr_t def = 0;
    int32_t index = -1;
    SyncCueDefinition d;
    auto read = [&](uintptr_t at, std::string& str) {
        uintptr_t address = 0;
        if (!observed.get(at, address) || !address) return false;
        str = text(address);
        return !str.empty();
    };
    return observed.get(table + 8 * number, def) && def >= base && def - base <= span - 0x60 &&
        observed.get(def + 0x34, index) && index == number &&
        observed.get(def + 0x2c, d.arguments) && observed.get(def + 0x38, d.flags) &&
        observed.get(def + 0x3c, d.kind) && read(def, d.name) && read(def + 8, d.format) &&
        read(def + 0x10, d.types) && read(def + 0x18, d.names) &&
        (d.presentation() || (initial && d.initializesModel())) && observed.unchanged();
}

// Same actor generation, same declared point, same actual handler. Compare
// complete histories on both sides, including markers on secondary models.
struct SyncCrossing {
    std::bitset<SyncFrame::maxLeaves> advance;
    std::vector<uint16_t> markers;
};

template<class IsCue>
bool syncCrossings(const SyncSeekTarget& goal, const SyncFrame& live, IsCue isCue, SyncCrossing& out) {
    const auto& saved = goal.phase;
    SyncCrossing result;
    if (saved.window.markers.size() > 4096 || !saved.window.sameTimeline(live.window)) return false;
    for (size_t i = 0; i < saved.window.markers.size(); ++i) {
        const auto& marker = saved.window.markers[i];
        if (saved.window.passed(i) == live.window.passed(i)) continue;
        const auto* target = goal.track(marker.leaf);
        const auto* current = live.track(marker.leaf);
        if (!target || !current || target->owner != current->owner || target->local != current->local ||
            marker.leaf >= SyncFrame::maxLeaves || !isCue(marker.number)) return false;
        if (saved.window.passed(i)) result.advance.set(marker.leaf);
        result.markers.push_back(static_cast<uint16_t>(i));
    }
    out = result;
    return true;
}

// Confirm both retirement on rewind and a newly delivered event on a
// forward seek. A matching animation time alone cannot establish that.
inline bool syncCuesObserved(const SyncSeekTarget& goal, const SyncFrame& next, int64_t applied,
    const std::vector<uint16_t>& markers) {
    const auto& saved = goal.phase;
    if (applied < saved.scene.tick || applied >= next.scene.tick ||
        !saved.scene.sameCast(next.scene) || saved.bindings != next.bindings ||
        !saved.window.sameTimeline(next.window)) return false;
    for (auto index : markers) {
        if (index >= saved.window.markers.size()) return false;
        const auto leaf = saved.window.markers[index].leaf;
        const auto* a = goal.track(leaf);
        const auto* b = next.track(leaf);
        if (!a || !b || a->owner != b->owner || a->local != b->local || !next.validTrack(*b)) return false;
        const auto row = std::find_if(b->rows.begin(), b->rows.end(),
            [=](const auto& entry) { return entry.marker == index; });
        if (saved.window.passed(index)) {
            if (row == b->rows.end() || row->triggered <= applied) return false;
        } else if (row != b->rows.end()) return false;
    }
    return true;
}
}
