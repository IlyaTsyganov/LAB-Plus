#pragma once

#include "encounter_inspector_model.h"
#include "encounter_execution_enums.h"
#include <deque>
#include <map>
#include <mutex>
#include <unordered_map>

struct EncounterExecutionArgument {
    std::string tag, schema, kind = "unknown", hex, text, quality = "unknown";
};
struct EncounterExecutionEvent {
    int script = -1, event = -1;
    std::string name, target, quality = "unknown";
    int enabled = -1, clientDisabled = -1;
    std::vector<EncounterExecutionArgument> arguments;
    bool operator==(const EncounterExecutionEvent& other) const {
        if (script != other.script || event != other.event || name != other.name || target != other.target ||
            quality != other.quality || enabled != other.enabled || clientDisabled != other.clientDisabled ||
            arguments.size() != other.arguments.size()) return false;
        for (size_t i = 0; i < arguments.size(); ++i) {
            const auto& a = arguments[i];
            const auto& b = other.arguments[i];
            if (a.tag != b.tag || a.schema != b.schema || a.kind != b.kind || a.hex != b.hex ||
                a.text != b.text || a.quality != b.quality) return false;
        }
        return true;
    }
};
struct EncounterExecutionDispatch {
    uint64_t occurrence = 0, observed = 0;
    int script = -1, event = -1;
    std::string name, status = "dispatched", quality = "unknown";
};
struct EncounterExecutionBinding {
    std::string command, quality;
    uint64_t occurrence = 0;
};
struct EncounterExecutionCommandReference {
    uintptr_t object = 0, vtable = 0;
    int32_t number = -1;
    std::string key;
    uint64_t registration = 0;
};
struct EncounterExecutionSnapshot {
    EncounterInspectorRequest request;
    uint64_t captured = 0;
    std::string phase = "waiting_callback", map, world, quality = "unavailable", detail;
    int script = -1;
    std::vector<EncounterExecutionEvent> events;
    std::vector<EncounterExecutionDispatch> dispatches;
    std::vector<EncounterExecutionBinding> bindings;
    std::vector<EncounterExecutionEnumValue> enums;
};
static std::string encounterExecutionHex(uint64_t value, unsigned digits = 16) {
    std::ostringstream out;
    out << std::hex << std::setfill('0') << std::setw(digits) << value;
    return out.str();
}
static std::string encounterExecutionBytes(const std::string& value) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (unsigned char c : value) {
        result += digits[c >> 4];
        result += digits[c & 15];
    }
    return result;
}
static std::string encounterExecutionContextKey(const EncounterInspectorRequest& request, const std::string& map, const std::string& world) {
    return request.token + ":" + world + ":" + std::to_string(map.size()) + ":" + map + ":" +
        std::to_string(request.manager) + ":" + std::to_string(request.generation);
}
static std::string serializeEncounterExecution(const EncounterExecutionSnapshot& snapshot) {
    if (snapshot.events.size() > 512 || snapshot.dispatches.size() > 512 || snapshot.bindings.size() > 128) return {};
    std::ostringstream out;
    const auto& request = snapshot.request;
    out << "#LABPLUS_ENCOUNTER_EXECUTION_V1\t" << request.process << '\t' << snapshot.captured << '\t' << request.token
        << '\t' << snapshot.phase << '\t' << encounterInspectorText(snapshot.map) << '\t' << snapshot.world << '\t'
        << request.manager << '\t' << request.generation << '\t' << snapshot.script << '\t' << snapshot.quality << '\t'
        << encounterInspectorText(snapshot.detail) << '\n';
    for (const auto& event : snapshot.events) {
        out << "P\t" << event.script << '\t' << event.event << '\t' << encounterInspectorText(event.name) << '\t'
            << encounterInspectorText(event.target) << '\t' << event.quality << '\t' << event.enabled << '\t'
            << event.clientDisabled << '\t' << event.arguments.size() << '\n';
        for (size_t index = 0; index < event.arguments.size(); ++index) {
            const auto& argument = event.arguments[index];
            out << "T\t" << event.script << '\t' << event.event << '\t' << index << '\t' << (argument.tag.empty() ? 0u : unsigned(static_cast<unsigned char>(argument.tag[0])))
                << '\t' << encounterInspectorText(argument.schema) << '\t' << argument.kind << '\t' << argument.hex << '\t'
                << encounterInspectorText(argument.text) << '\t' << argument.quality << '\n';
        }
    }
    for (const auto& item : snapshot.dispatches) {
        out << "D\t" << item.occurrence << '\t' << item.script << '\t' << item.event << '\t' << encounterInspectorText(item.name)
            << '\t' << item.status << '\t' << item.quality << '\t' << item.observed << '\n';
    }
    for (const auto& item : snapshot.bindings) out << "B\t" << item.command << '\t' << item.occurrence << '\t' << item.quality << '\n';
    for (const auto& item : snapshot.enums) {
        out << "E\t" << encounterInspectorText(item.type) << '\t' << encounterInspectorText(item.symbol) << '\t'
            << encounterExecutionHex(item.value) << '\t' << item.quality << '\n';
    }
    auto text = out.str();
    return text.size() <= 4000000 ? text : std::string{};
}

// Copied provenance has its own occurrence identity. Neither a list position nor
// an object's allocator address is treated as an execution ID. Destruction and
// every registration retire an older binding before admitting a new one.
class EncounterExecutionLedger {
    struct Registered {
        uint64_t occurrence = 0;
        uint64_t registration = 0;
        uintptr_t vtable = 0;
        int32_t number = -1;
    };
    mutable std::mutex mutex;
    std::string context;
    uint64_t nextOccurrence = 0;
    uint64_t nextRegistration = 0;
    bool partial = false;
    std::map<std::pair<int, int>, EncounterExecutionEvent> events;
    std::deque<EncounterExecutionDispatch> dispatches;
    std::unordered_map<uintptr_t, Registered> commands;
    std::unordered_map<uintptr_t, uint64_t> pending;
public:
    void reset(const std::string& nextContext) {
        std::lock_guard<std::mutex> lock(mutex);
        if (context == nextContext) return;
        context = nextContext;
        events.clear();
        dispatches.clear();
        commands.clear();
        pending.clear();
        partial = false;
    }
    uint64_t begin(const std::string& expectedContext, const EncounterExecutionEvent& event, uint64_t observed) {
        std::lock_guard<std::mutex> lock(mutex);
        if (context.empty() || context != expectedContext || !observed || event.script < 0 || event.event < 0) return 0;
        const auto key = std::make_pair(event.script, event.event);
        const auto previous = events.find(key);
        if (previous != events.end() && !(previous->second == event)) {
            // A changed loaded descriptor cannot retroactively rewrite an old
            // dispatch's meaning. Withdraw this context's history instead.
            events.clear();
            dispatches.clear();
            commands.clear();
            pending.clear();
            partial = true;
        }
        if (events.size() >= 512 && !events.count(key)) {
            partial = true;
            return 0;
        }
        events[key] = event;
        const auto occurrence = ++nextOccurrence;
        dispatches.push_back({occurrence, observed, event.script, event.event, event.name, "dispatched", "exact"});
        if (dispatches.size() > 512) {
            const auto retired = dispatches.front().occurrence;
            dispatches.pop_front();
            for (auto it = commands.begin(); it != commands.end();) {
                if (it->second.occurrence == retired) it = commands.erase(it);
                else ++it;
            }
            partial = true;
        }
        return occurrence;
    }
    void finish(uint64_t occurrence, bool returned) {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto& dispatch : dispatches) {
            if (dispatch.occurrence == occurrence) dispatch.status = returned ? "returned" : "error";
        }
    }
    void retire(uintptr_t object) noexcept {
        std::lock_guard<std::mutex> lock(mutex);
        commands.erase(object);
        pending.erase(object);
    }
    uint64_t beginRegistration(uintptr_t object) {
        std::lock_guard<std::mutex> lock(mutex);
        commands.erase(object);
        pending.erase(object);
        if (!object || pending.size() >= 4096) {
            partial = true;
            return 0;
        }
        const auto receipt = ++nextRegistration;
        pending.emplace(object, receipt);
        return receipt;
    }
    void registration(uintptr_t object, uintptr_t vtable, int32_t number, uint64_t occurrence, uint64_t receipt) {
        std::lock_guard<std::mutex> lock(mutex);
        const auto mutation = pending.find(object);
        if (!receipt || mutation == pending.end() || mutation->second != receipt) return;
        pending.erase(mutation);
        if (!object || !vtable || !occurrence) return;
        const auto found = std::find_if(dispatches.begin(), dispatches.end(),
            [occurrence](const auto& dispatch) { return dispatch.occurrence == occurrence; });
        if (found == dispatches.end() || found->quality != "exact") return;
        if (commands.size() >= 4096) {
            partial = true;
            return;
        }
        commands.emplace(object, Registered{occurrence, receipt, vtable, number});
    }
    uint64_t version(uintptr_t object) const {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = commands.find(object);
        return found == commands.end() ? 0 : found->second.registration;
    }
    std::optional<EncounterExecutionBinding> binding(uintptr_t object, uintptr_t vtable, int32_t number,
        const std::string& key) const {
        std::lock_guard<std::mutex> lock(mutex);
        const auto found = commands.find(object);
        if (found == commands.end() || found->second.vtable != vtable || found->second.number != number) return {};
        return EncounterExecutionBinding{key, "exact", found->second.occurrence};
    }
    void copy(EncounterExecutionSnapshot& into, const std::vector<EncounterExecutionCommandReference>& references = {}) const {
        std::lock_guard<std::mutex> lock(mutex);
        for (const auto& event : events) into.events.push_back(event.second);
        into.dispatches.assign(dispatches.begin(), dispatches.end());
        into.quality = partial ? "partial" : "exact";
        for (const auto& reference : references) {
            const auto found = commands.find(reference.object);
            if (found != commands.end() && reference.registration && found->second.registration == reference.registration &&
                found->second.vtable == reference.vtable && found->second.number == reference.number) {
                into.bindings.push_back({reference.key, "exact", found->second.occurrence});
            }
        }
        into.detail = "Observed dispatch provenance only; earlier/asynchronous commands and unobserved events remain unknown. Returned is not condition satisfaction or encounter completion.";
    }
};
