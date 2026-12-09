#pragma once
#include "scene_model.h"
#include "level_identity.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <optional>
#include <locale>
#include <sstream>
#include <unordered_map>

struct EncounterHighlightRequest {
    uint32_t process = 0, manager = 0, managerGeneration = 0, target = 0, targetGeneration = 0;
    uint64_t created = 0, revision = 0;
    std::string token, mode, map, world, targetClass;
};
struct EncounterHighlightTrigger {
    std::string role, field, name, className, geometry = "none", status = "unavailable";
    uint32_t id = 0, generation = 0;
};
struct EncounterHighlightFrame {
    EncounterHighlightRequest request;
    uint64_t captured = 0;
    std::string status = "unavailable", geometry = "none", detail;
    uint32_t unavailable = 0;
    LevelIdentity level;
    EntityReference manager, target;
    float bounds[6]{};
    std::vector<EncounterHighlightTrigger> triggers;
};
static bool sameEncounterHighlightSelection(const EncounterHighlightRequest& a, const EncounterHighlightRequest& b) {
    return a.process == b.process && a.token == b.token && a.revision == b.revision && a.mode == b.mode &&
        a.map == b.map && a.world == b.world && a.manager == b.manager && a.managerGeneration == b.managerGeneration &&
        a.target == b.target && a.targetGeneration == b.targetGeneration && a.targetClass == b.targetClass;
}
// Replayed renewal after removal/takeover must not revive a retired revision.
// Explicit selection advances that owner's revision. The bounded owner table
// fails closed rather than forgetting history while the process remains live.
class EncounterHighlightLease {
    struct Owner { EncounterHighlightRequest latest; bool retired = false; };
    std::unordered_map<std::string, Owner> owners;
    std::optional<EncounterHighlightRequest> selected;
public:
    std::optional<EncounterHighlightRequest> update(const std::optional<EncounterHighlightRequest>& next, uint64_t now = 0, bool removed = true) {
        // Expired records cannot be replayed with their original timestamp.
        // Keep only the short replay horizon, not every inspector ever opened.
        for (auto it = owners.begin(); it != owners.end();) {
            if ((!selected || selected->token != it->first) && now > it->second.latest.created && now - it->second.latest.created > 4000) it = owners.erase(it);
            else ++it;
        }
        auto retire = [&] { if (selected) owners.at(selected->token).retired = true; selected.reset(); };
        if (!next) {
            if (removed) retire();
            else selected.reset(); // Temporary unreadability/expiry withdraws, not an explicit clear.
            return {};
        }
        auto found = owners.find(next->token);
        if (found != owners.end()) {
            const auto& previous = found->second;
            if (next->revision < previous.latest.revision ||
                (next->revision == previous.latest.revision && (previous.retired || next->created < previous.latest.created ||
                    !sameEncounterHighlightSelection(*next, previous.latest)))) { retire(); return {}; }
        } else if (owners.size() >= 64) { retire(); return {}; }
        if (selected && selected->token != next->token) retire();
        owners[next->token] = {*next, false};
        selected = next;
        return selected;
    }
};
static std::vector<std::string> encounterHighlightCells(const std::string& line) {
    std::vector<std::string> fields;
    size_t start = 0;
    for (size_t i = 0; i <= line.size(); ++i) if (i == line.size() || line[i] == '\t') {
        fields.push_back(line.substr(start, i - start));
        start = i + 1;
    }
    return fields;
}
static bool encounterHighlightCell(const std::string& value) {
    return value.size() <= 1024 && std::all_of(value.begin(), value.end(), [](unsigned char c) { return c >= 32 && c != 127; });
}
static std::optional<uint64_t> encounterHighlightNumber(const std::string& text) {
    uint64_t value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size()) return {};
    return value;
}
static bool encounterHighlightFresh(uint64_t created, uint64_t now, uint64_t ttl) {
    return created <= now ? now - created <= ttl : created - now <= 1000;
}
static std::optional<EncounterHighlightRequest> parseEncounterHighlightRequest(const std::string& line, uint32_t process, uint64_t now) {
    const auto c = encounterHighlightCells(line);
    if (line.size() > 4096 || c.size() != 13 || c[0] != "#LABPLUS_ENCOUNTER_HIGHLIGHT_REQUEST_V1" ||
        !std::all_of(c.begin(), c.end(), encounterHighlightCell) || c[3].size() != 32 ||
        !std::all_of(c[3].begin(), c[3].end(), [](char v) { return (v >= '0' && v <= '9') || (v >= 'a' && v <= 'f'); }) ||
        (c[5] != "inspect" && c[5] != "pin") || c[6].empty()) return {};
    const auto pid = encounterHighlightNumber(c[1]), created = encounterHighlightNumber(c[2]), revision = encounterHighlightNumber(c[4]);
    const auto manager = encounterHighlightNumber(c[8]), generation = encounterHighlightNumber(c[9]);
    const auto target = encounterHighlightNumber(c[10]), targetGeneration = encounterHighlightNumber(c[11]);
    const auto separator = c[7].find(':');
    if (separator == std::string::npos) return {};
    const auto map = encounterHighlightNumber(c[7].substr(0, separator)), world = encounterHighlightNumber(c[7].substr(separator + 1));
    if (!pid || *pid != process || !process || !created || !encounterHighlightFresh(*created, now, 3000) || !revision || !*revision ||
        !manager || *manager > UINT32_MAX || !generation || *generation > UINT32_MAX || !target || *target > UINT32_MAX ||
        !targetGeneration || *targetGeneration > UINT32_MAX || !map || !*map || !world || !*world ||
        (c[5] == "pin" && c[12].empty()) || (c[5] == "inspect" && (*target || *targetGeneration || !c[12].empty()))) return {};
    return EncounterHighlightRequest{process, uint32_t(*manager), uint32_t(*generation), uint32_t(*target), uint32_t(*targetGeneration),
        *created, *revision, c[3], c[5], c[6], c[7], c[12]};
}
static bool encounterHighlightBounds(const float* bounds) {
    for (unsigned i = 0; i < 3; ++i) if (!std::isfinite(bounds[i]) || !std::isfinite(bounds[i + 3]) ||
        fabsf(bounds[i]) > 1000000 || fabsf(bounds[i + 3]) > 1000000 || bounds[i + 3] - bounds[i] <= .00001f) return false;
    return true;
}
static void appendEncounterHighlightBounds(std::vector<Vertex>& vertices, const EncounterHighlightFrame& frame) {
    if (frame.geometry != "bounds" || !encounterHighlightBounds(frame.bounds)) return;
    for (unsigned corner = 0; corner < 8; ++corner) for (unsigned bit : {1u, 2u, 4u}) if (!(corner & bit)) {
        for (unsigned index : {corner, corner | bit}) {
            Vertex vertex{};
            vertex.position = {frame.bounds[index & 1 ? 3 : 0], frame.bounds[index & 2 ? 4 : 1], frame.bounds[index & 4 ? 5 : 2]};
            vertex.color[0] = 1.f; vertex.color[1] = .68f; vertex.color[2] = .08f; vertex.color[3] = 1.f;
            vertices.push_back(vertex);
        }
    }
}
static std::string serializeEncounterHighlight(const EncounterHighlightFrame& frame) {
    const auto& r = frame.request;
    auto clean = [](std::string value) { if (value.size() > 1024) value.resize(1024); for (auto& c : value) if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' '; return value; };
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "#LABPLUS_ENCOUNTER_HIGHLIGHT_V1\t" << r.process << '\t' << frame.captured << '\t' << r.token << '\t' << r.revision
        << '\t' << frame.status << '\t' << clean(r.map) << '\t' << r.world << '\t' << r.manager << '\t' << r.managerGeneration
        << '\t' << r.target << '\t' << r.targetGeneration << '\t' << clean(r.targetClass) << '\t' << frame.geometry << '\t'
        << clean(frame.detail) << '\t' << frame.unavailable << '\n';
    for (const auto& t : frame.triggers) out << "T\t" << t.role << '\t' << t.field << '\t' << t.id << '\t' << t.generation << '\t'
        << clean(t.name) << '\t' << clean(t.className) << '\t' << t.geometry << '\t' << t.status << '\n';
    return out.str();
}
