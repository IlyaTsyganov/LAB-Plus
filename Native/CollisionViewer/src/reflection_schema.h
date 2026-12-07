#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Copied reflection descriptions are shared by feature-specific validators.
// Lookup results borrow the provider's schema for the duration of a capture.
struct GraphField {
    std::string name;
    std::string type;
    std::string ops;
    uint32_t offset = 0;
    uint32_t size = 0;
};

struct GraphProperty {
    std::string name;
    std::string type;
    std::string ops;
    uintptr_t getter = 0;
};

struct GraphType {
    uint32_t size = 0;
    std::string parent;
    std::vector<GraphField> fields;
    bool complete = false;
    std::vector<GraphProperty> properties;
};

using GraphLookup = std::function<const GraphType&(const std::string&)>;

// Retain the established query name and first-match behavior for all callers.
static const GraphField* enemyTelemetryField(const GraphType& schema, const char* name) {
    for (const auto& field : schema.fields) {
        if (field.name == name) {
            return &field;
        }
    }
    return nullptr;
}
