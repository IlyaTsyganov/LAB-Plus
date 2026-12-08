#pragma once

#include "../src/ai_freeze_cvar_gate.h"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>

static void checkAiGateExpect(bool value, const char* message) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

struct AiGateFixture {
    std::map<std::string, AiFreezeCvarValue> values{
        {"ai_enablePhysics", {1, 2, 3, 1, "1"}},
        {"ai_enable", {1, 4, 5, 1, "1"}}
    };
    std::set<std::string> unreadable, undeliverable, ignoreDelivered;
    std::vector<std::string> events;
    std::map<std::string, unsigned> delivered;
    unsigned unavailableAfterNextWrite = 0, pendingUnavailable = 0;
    AiFreezeCvarGate gate{{"ai_enablePhysics", "ai_enable"}};

    AiFreezeCvarOperations operations() {
        return {
            [this](const char* name) -> std::optional<AiFreezeCvarValue> {
                events.push_back(std::string("read:") + name);
                if (pendingUnavailable) {
                    --pendingUnavailable;
                    return {};
                }
                if (unreadable.count(name)) {
                    return {};
                }
                return values.at(name);
            },
            [this](const char* name, const AiFreezeCvarValue& expected, const char* text) {
                events.push_back(std::string("write:") + name + "=" + text);
                auto& value = values.at(name);
                if (undeliverable.count(name) || !value.sameIdentity(expected) || !value.sameValue(expected)) {
                    return false;
                }
                ++delivered[name];
                if (!ignoreDelivered.count(name)) {
                    value.number = text[0] == '0' ? 0 : 1;
                    value.text = text;
                }
                pendingUnavailable = unavailableAfterNextWrite;
                unavailableAfterNextWrite = 0;
                return true;
            }
        };
    }
    void start() {
        gate.request(true);
        gate.poll(operations(), true);
    }
    unsigned calls() const {
        unsigned count = 0;
        for (const auto& entry : delivered) {
            count += entry.second;
        }
        return count;
    }
};

static void checkAiFreezeCvarGate() {
    {
        AiGateFixture f;
        f.gate.request(true);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.ready() && !f.gate.tracking() && !f.calls(),
            "paused/loading acquisition cannot report or deliver a movement gate");
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.ready() && f.gate.tracking() && f.calls() == 2 &&
            f.values.at("ai_enablePhysics").number == 0 && f.values.at("ai_enable").number == 0,
            "movement readiness requires the real gate configuration observed zero");
        checkAiGateExpect(f.gate.status().find("ai_enablePhysics original=1; ownership=owned-zero") != std::string::npos &&
            f.gate.status().find("ai_enable original=1; ownership=owned-zero") != std::string::npos,
            "query diagnostics distinguish captured originals and ownership of both global settings");
        checkAiGateExpect(f.events.size() >= 4 && f.events[0] == "read:ai_enablePhysics" &&
            f.events[1] == "read:ai_enable" && f.events[2] == "read:ai_enablePhysics" &&
            f.events[3] == "write:ai_enablePhysics=0",
            "all original group values are captured before any setter is delivered");
        // Actor/map identities do not participate in this process-global owner.
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking() && !f.gate.ready() && f.calls() == 4 &&
            f.values.at("ai_enablePhysics").number == 1 && f.values.at("ai_enable").number == 1,
            "loading/map-change/companion release restores global configuration without playable-level admission");
    }
    {
        AiGateFixture f;
        f.unreadable.insert("ai_enable");
        f.start();
        checkAiGateExpect(!f.calls() && !f.gate.tracking() && !f.gate.ready(),
            "missing second cvar prevents changing even the readable first cvar");
        f.unreadable.clear();
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.ready(), "temporary acquisition read failure remains retryable");
    }
    {
        AiGateFixture f;
        f.values.at("ai_enable").bindingSupported = false;
        f.start();
        checkAiGateExpect(!f.calls() && !f.gate.tracking() && !f.gate.ready(),
            "foreign Find binding blocks the entire group before any original is owned");
    }
    {
        AiGateFixture f;
        for (auto& entry : f.values) {
            entry.second.number = 0;
            entry.second.text = "0";
        }
        f.start();
        checkAiGateExpect(f.gate.ready() && !f.calls(), "pre-existing zero gates are borrowed without setters");
        checkAiGateExpect(f.gate.status().find("original=0; ownership=borrowed-zero") != std::string::npos,
            "query diagnostics identify pre-existing borrowed zero instead of claiming ownership");
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking() && !f.calls() && f.values.at("ai_enablePhysics").number == 0,
            "borrowed pre-existing zero is never restored to one");
    }
    {
        AiGateFixture f;
        f.values.at("ai_enablePhysics").number = 0;
        f.values.at("ai_enablePhysics").text = "0";
        f.start();
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(f.calls() == 2 && !f.delivered.count("ai_enablePhysics") &&
            f.values.at("ai_enablePhysics").number == 0 && f.values.at("ai_enable").number == 1,
            "mixed borrowed/owned groups restore only the modified member");
    }
    {
        AiGateFixture f;
        f.ignoreDelivered.insert("ai_enable");
        f.start();
        checkAiGateExpect(f.gate.aborted() && !f.gate.ready() && !f.gate.tracking() && f.calls() == 3 &&
            f.values.at("ai_enablePhysics").number == 1 && f.values.at("ai_enable").number == 1,
            "observed second-member rejection rolls back only the first owned override");
    }
    for (unsigned changedIdentity = 0; changedIdentity < 4; ++changedIdentity) {
        AiGateFixture f;
        f.start();
        auto& changed = f.values.at("ai_enablePhysics");
        if (changedIdentity == 0) {
            changed.number = 1;
            changed.text = "1";
        } else if (changedIdentity == 1) {
            ++changed.system;
        } else if (changedIdentity == 2) {
            ++changed.variable;
        } else {
            ++changed.data;
        }
        const auto foreign = changed;
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.aborted() && !f.gate.ready() && !f.gate.requested() && !f.gate.tracking() &&
            f.values.at("ai_enablePhysics").sameIdentity(foreign) && f.values.at("ai_enablePhysics").sameValue(foreign) &&
            f.delivered.at("ai_enablePhysics") == 1 && f.values.at("ai_enable").number == 1,
            "external value/system/object/data intervention is preserved while other owned gates restore");
    }
    {
        AiGateFixture f;
        f.undeliverable.insert("ai_enablePhysics");
        f.start();
        checkAiGateExpect(!f.calls() && !f.gate.ready() && f.gate.tracking(),
            "known pre-call acquisition refusal remains pending without false movement success");
        f.undeliverable.clear();
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.ready() && f.calls() == 2, "safe not-delivered acquisition retries after guards recover");
    }
    {
        AiGateFixture f;
        f.unavailableAfterNextWrite = 1;
        f.start();
        checkAiGateExpect(!f.gate.ready() && f.gate.tracking() && f.calls() == 1,
            "ambiguous delivered acquisition retains ownership and withholds readiness");
        f.gate.poll(f.operations(), true);
        checkAiGateExpect(f.gate.ready() && f.delivered.at("ai_enablePhysics") == 1 && f.calls() == 2,
            "later observed zero completes acquisition without replaying the delivered setter");
    }
    {
        AiGateFixture f;
        f.start();
        f.undeliverable.insert("ai_enablePhysics");
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(f.gate.tracking() && !f.gate.ready() && f.delivered.at("ai_enablePhysics") == 1,
            "known pre-call restore refusal keeps process ownership during loading");
        f.undeliverable.clear();
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking() && f.delivered.at("ai_enablePhysics") == 2,
            "safe not-delivered release retries without a playable map");
    }
    {
        AiGateFixture f;
        f.start();
        f.ignoreDelivered.insert("ai_enablePhysics");
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(f.gate.tracking() && f.delivered.at("ai_enablePhysics") == 2,
            "delivered but unobserved restoration is never replayed");
        f.values.at("ai_enablePhysics").number = 1;
        f.values.at("ai_enablePhysics").text = "1";
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking(), "later observed restore releases retained process ownership");
    }
    {
        AiGateFixture f;
        f.start();
        f.unavailableAfterNextWrite = 1;
        f.gate.request(false);
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(f.gate.tracking(), "ambiguous post-restore read retains process ownership");
        f.gate.poll(f.operations(), false);
        checkAiGateExpect(!f.gate.tracking() && f.delivered.at("ai_enablePhysics") == 2,
            "post-restore observation recovers without repeating a delivered setter");
    }
    std::puts("PASS: AI cvar gate group capture, movement readiness, process lifetime, borrowed values, external changes and delivery ownership (synthetic setter callbacks)");
}
