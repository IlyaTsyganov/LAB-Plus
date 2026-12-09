#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <istream>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

struct EncounterInspectorRequest {
    uint32_t process = 0, manager = 0, generation = 0;
    uint64_t captured = 0;
    std::string token;
};

static std::optional<EncounterInspectorRequest> parseEncounterInspectorRequest(const std::string& text,
    uint32_t process, uint64_t now) {
    if (text.empty() || text.size() > 512 || text.find('\0') != std::string::npos) return {};
    std::string line = text;
    if (!line.empty() && line.back() == '\n') line.pop_back();
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::vector<std::string> cells;
    size_t begin = 0;
    for (;;) {
        const auto end = line.find('\t', begin);
        cells.push_back(line.substr(begin, end == std::string::npos ? end : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    if (cells.size() != 6 || cells[0] != "#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1" || cells[3].size() != 32 ||
        !std::all_of(cells[3].begin(), cells[3].end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); })) return {};
    auto number = [](const std::string& value, uint64_t maximum) -> std::optional<uint64_t> {
        if (value.empty() || value.size() > 20) return {};
        uint64_t result = 0;
        for (char c : value) {
            if (c < '0' || c > '9' || result > (maximum - uint64_t(c - '0')) / 10) return {};
            result = result * 10 + uint64_t(c - '0');
        }
        return result;
    };
    const auto pid = number(cells[1], UINT32_MAX), time = number(cells[2], UINT64_MAX);
    const auto manager = number(cells[4], UINT32_MAX), generation = number(cells[5], UINT32_MAX);
    if (!pid || !*pid || *pid != process || !time || !manager || !generation ||
        (*time > now && *time - now > 1000) || (now >= *time && now - *time > 4000)) return {};
    return EncounterInspectorRequest{uint32_t(*pid), uint32_t(*manager), uint32_t(*generation), *time, cells[3]};
}

static std::optional<EncounterInspectorRequest> readEncounterInspectorRequestRecord(std::istream& input,
    uint32_t process, uint64_t now) {
    // Bound the actual read, including a file replaced/grown after opening.
    // The extra byte distinguishes a maximum-sized record from oversized input.
    std::array<char, 513> bytes{};
    input.read(bytes.data(), std::streamsize(bytes.size()));
    const auto length = input.gcount();
    if (input.bad() || length < 1 || length > 512) return {};
    return parseEncounterInspectorRequest(std::string(bytes.data(), size_t(length)), process, now);
}

struct EncounterInspectorCommand {
    std::string key, parent, kind = "other", type, detail, label;
    std::optional<int64_t> target, progress, budget, tracked;
    int disabled = -1, initialized = -1, waiting = -1;
    std::string threshold = "unknown";
};

struct EncounterInspectorActor {
    std::string command, className, name, state = "unknown", membership, detail;
    uint32_t id = 0, generation = 0;
    std::optional<double> health, maximum;
};

struct EncounterInspectorSnapshot {
    EncounterInspectorRequest request;
    uint64_t captured = 0;
    std::string phase = "waiting_callback", map, world, managerName, detail;
    int script = -1;
    uint32_t unavailable = 0;
    std::vector<EncounterInspectorCommand> commands;
    std::vector<EncounterInspectorActor> actors;
};

static std::string encounterInspectorText(std::string text) {
    for (char& c : text) if (static_cast<unsigned char>(c) < 32 || c == 127) c = ' ';
    if (text.size() > 1024) text.resize(1024);
    return text;
}

static std::string serializeEncounterInspector(const EncounterInspectorSnapshot& snapshot) {
    if (snapshot.commands.size() > 128 || snapshot.actors.size() > 2048) return {};
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(9);
    auto integer = [](const std::optional<int64_t>& value) { return value ? std::to_string(*value) : "?"; };
    auto real = [](const std::optional<double>& value) {
        if (!value || !std::isfinite(*value)) return std::string("?");
        std::ostringstream text;
        text.imbue(std::locale::classic());
        text << std::setprecision(9) << *value;
        return text.str();
    };
    const auto& request = snapshot.request;
    out << "#LABPLUS_ENCOUNTER_INSPECTOR_V1\t" << request.process << '\t' << snapshot.captured << '\t' << request.token << '\t'
        << snapshot.phase << '\t' << encounterInspectorText(snapshot.map) << '\t' << snapshot.world << '\t' << request.manager << '\t'
        << request.generation << '\t' << snapshot.script << '\t' << snapshot.unavailable << '\t'
        << encounterInspectorText(snapshot.managerName) << '\t' << encounterInspectorText(snapshot.detail) << '\n';
    for (const auto& row : snapshot.commands) {
        out << "C\t" << row.key << '\t' << row.parent << '\t' << row.kind << '\t' << encounterInspectorText(row.type) << '\t'
            << integer(row.target) << '\t' << integer(row.progress) << '\t' << integer(row.budget) << '\t' << integer(row.tracked) << '\t'
            << row.disabled << '\t' << row.initialized << '\t' << row.waiting << '\t' << row.threshold << '\t'
            << encounterInspectorText(row.detail) << '\t' << encounterInspectorText(row.label) << '\n';
    }
    for (const auto& row : snapshot.actors) {
        out << "A\t" << row.command << '\t' << row.id << '\t' << row.generation << '\t' << encounterInspectorText(row.className) << '\t'
            << encounterInspectorText(row.name) << '\t' << real(row.health) << '\t' << real(row.maximum) << '\t' << row.state << '\t'
            << encounterInspectorText(row.membership) << '\t' << encounterInspectorText(row.detail) << '\n';
    }
    auto result = out.str();
    return result.size() <= 4'000'000 ? result : std::string{};
}
