#pragma once

#include "ai_freeze_switch.h"
#include <atomic>
#include <cstring>
#include <functional>
#include <mutex>
#include <utility>

// Constructor metadata only: deliberately outside labCvarDefinitions and its
// saved-setting lookup, aliases, INI polling and companion request transport.
static constexpr LabCvarDefinition aiFreezeSwitchDefinition{
    "labplus_ai_freeze", nullptr, nullptr, 0, 0, 1, nullptr,
    "Requested process-local AI freeze (0/1). 1 pauses AI Think and movement; 0 restores captured original values. This value is the request, not observed success. Use labplus_ai_freeze_status for observed gates and restoration details."
};

class TransientAiFreezeCvar {
    struct Sample { int value = 0; std::string text; };
    OwnedLabCvar owned;
    LabCvarBackend backend;
    std::function<void(int)> queue;
    AiFreezeSwitchPolicy policy;
    std::optional<Sample> sampled;
    std::atomic<bool> initialized{false}, registrationBlocked{false};
    mutable std::mutex statusMutex;
    std::string published = "Transient native freeze control is not registered yet.";

    void publish(const std::string& text) {
        std::lock_guard<std::mutex> lock(statusMutex);
        published = text;
    }
    bool read(Sample& value) const {
        const auto address = reinterpret_cast<uintptr_t>(owned.object);
        const WallMemory memory;
        uintptr_t data = 0, after = 0;
        int flags = 0;
        return backend.find && backend.find(aiFreezeSwitchDefinition.name) == address &&
            memory.get(address, data) && data == address + 8 &&
            readLabCvarValue(memory, address, aiFreezeSwitchDefinition.name, value.value, value.text) &&
            memory.get(data + 64, flags) && (flags & 3) == 1 && (flags & 0x10) != 0 && (flags & 0x10000) == 0 &&
            (value.value == 0 || value.value == 1) && value.text == std::to_string(value.value) &&
            memory.get(address, after) && after == data && backend.find(aiFreezeSwitchDefinition.name) == address;
    }
    void block(const MeathookHudApi& api, const char* reason) {
        initialized = false;
        if (registrationBlocked) return;
        registrationBlocked = true;
        sampled.reset();
        // A lost input channel must not strand LAB-owned AI gates. The feature
        // owner still performs guarded, grouped restoration on its callback.
        if (queue) queue(0);
        publish(std::string("control=unavailable; requested=0; restoration queued. ") + reason);
        api.consolePrint("labplus_ai_freeze: %s\n", reason);
    }
    bool set(const MeathookHudApi& api, const Sample& expected, int value) {
        Sample before;
        if (!read(before)) {
            block(api, "The freeze cvar binding changed before feedback; owned AI restoration was requested.");
            return false;
        }
        if (before.value != expected.value || before.text != expected.text) {
            publish(policy.status() + "; newer native input awaits the next game callback.");
            return false;
        }
        const auto text = std::to_string(value);
        backend.write(aiFreezeSwitchDefinition.name, text.c_str());
        Sample after;
        if (!read(after) || after.value != value || after.text != text) {
            block(api, "The transient native cvar update was not observed; owned AI restoration was requested.");
            return false;
        }
        policy.mirrored(value);
        sampled = after;
        return true;
    }
public:
    bool ready() const { return initialized; }
    bool blocked() const { return registrationBlocked; }
    bool initializeBackend(const MeathookHudApi& api, LabCvarBackend engine, std::function<void(int)> enqueue) {
        if (initialized) return true;
        if (registrationBlocked) return false;
        backend = std::move(engine);
        queue = std::move(enqueue);
        if (!backend.find || !backend.create || !backend.write || !queue) return false;
        if (backend.find(aiFreezeSwitchDefinition.name)) {
            block(api, "The freeze cvar name belongs to another module; its value was not changed.");
            return false;
        }
        int known = 0;
        std::string knownText;
        if (!readLabCvarValue(WallMemory{}, backend.find("com_debugHUD"), "com_debugHUD", known, knownText)) return false;
        std::memcpy(owned.initial, "0", 2);
        backend.create(owned, aiFreezeSwitchDefinition);
        if (!completeOwnedLabCvarMetadata(owned, aiFreezeSwitchDefinition)) {
            block(api, "The freeze cvar has foreign storage; native control was withheld.");
            return false;
        }
        Sample initial;
        if (!read(initial) || initial.value != 0 || initial.text != "0") {
            block(api, "The nonpersistent native freeze boolean could not be verified.");
            return false;
        }
        initialized = true;
        sampled = initial;
        policy.mirrored(0);
        publish("requested=0; observed=no; pending=no; failed=no; transient native control ready.");
        return true;
    }
    // Called before the AI feature's frame. Only this callback accesses native
    // cvar bindings; console actions and binds use the engine's normal setter.
    void poll(const MeathookHudApi& api, bool available) {
        if (!initialized) return;
        Sample current;
        if (!read(current)) {
            block(api, "The freeze cvar binding changed or became unreadable; foreign data was not written.");
            return;
        }
        if (current.value != 0 && current.value != 1) {
            block(api, "The freeze cvar no longer contains a native boolean; owned AI restoration was requested.");
            return;
        }
        sampled = current;
        const auto request = policy.observe(current.value, available);
        if (request) queue(*request);
    }
    // Called after the feature frame, including its early-return/failure paths.
    // Recheck the sampled input before mirroring so a newer engine edit wins
    // on the next frame instead of being overwritten by older feedback.
    void feedback(const MeathookHudApi& api, const AiFreezeSwitchFeedback& state, bool available) {
        const int desired = policy.feedback(state, available);
        if (!initialized) return;
        Sample current;
        if (!read(current)) {
            block(api, "The freeze cvar binding changed during feedback; owned AI restoration was requested.");
            return;
        }
        if (!sampled || sampled->value != current.value || sampled->text != current.text) {
            publish(policy.status() + "; newer native input awaits the next game callback.");
            return;
        }
        if (current.value != desired || current.text != std::to_string(desired)) {
            if (!set(api, current, desired)) return;
        }
        publish(policy.status() + "; transient native control ready.");
    }
    std::string status() const {
        std::lock_guard<std::mutex> lock(statusMutex);
        return published;
    }
};
