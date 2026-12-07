#include "../src/reflection_schema.h"
#include "../src/vector_math.h"
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <unordered_map>

#if defined(_WINDOWS_) || defined(VK_VERSION_1_0)
#error Reflection schemas and vector values must not import Windows or Vulkan.
#endif

static_assert(std::is_aggregate_v<GraphField>);
static_assert(std::is_aggregate_v<GraphProperty>);
static_assert(std::is_aggregate_v<GraphType>);
static_assert(std::is_same_v<GraphLookup::result_type, const GraphType&>);

static void expect(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

static void schemaValues() {
    GraphField field;
    GraphProperty property;
    GraphType type;
    expect(field.name.empty() && field.type.empty() && field.ops.empty() && field.offset == 0 && field.size == 0 &&
        property.name.empty() && property.type.empty() && property.ops.empty() && property.getter == 0 &&
        type.size == 0 && type.parent.empty() && type.fields.empty() && !type.complete && type.properties.empty(),
        "missing reflection stays incomplete and does not invent an offset or getter");

    type = { 128, "parent", { { "health", "float", "", 16, 4 }, { "health", "float", "", 32, 4 } }, true,
        { { "enabled", "bool", "", 0x1234 } } };
    expect(type.size == 128 && type.parent == "parent" && type.complete && type.properties[0].getter == 0x1234,
        "existing aggregate construction retains schema and property field order");
    expect(enemyTelemetryField(type, "health") == &type.fields[0],
        "a duplicate field name retains the established first-match query");
    expect(!enemyTelemetryField(type, "Health") && !enemyTelemetryField(type, "missing"),
        "field lookup stays case sensitive and does not fabricate a missing field");
    auto copy = type;
    copy.fields[0].name = "changed";
    copy.properties[0].getter = 0;
    expect(type.fields[0].name == "health" && type.properties[0].getter == 0x1234,
        "copied reflection descriptions own their field and property values");
}

static void borrowedLookup() {
    std::unordered_map<std::string, GraphType> schemas;
    schemas["empty"] = { 8, "", {}, true };
    schemas["sample"] = { 32, "empty", { { "value", "int", "", 8, 4 } }, true };
    const GraphType missing;
    GraphLookup lookup = [&](const std::string& name) -> const GraphType& {
        auto found = schemas.find(name);
        return found == schemas.end() ? missing : found->second;
    };
    auto anotherConsumer = lookup;
    expect(&lookup("sample") == &schemas.at("sample") && &anotherConsumer("sample") == &schemas.at("sample"),
        "independent consumers borrow the provider's production schema without copying it");
    expect(lookup("empty").complete && lookup("empty").fields.empty() &&
        !lookup("missing").complete && &lookup("missing") == &missing,
        "an observed empty schema remains distinct from unavailable metadata");
}

static void sharedVectorOperations() {
    const Vec3 origin{ 10, 20, 30 };
    const auto offset = motionScale(cross({ 1, 0, 0 }, { 0, 1, 0 }), 4);
    const auto point = motionAdd(origin, offset);
    const auto recovered = subtract(point, origin);
    expect(recovered.x == 0 && recovered.y == 0 && recovered.z == 4 && dot(recovered, recovered) == 16,
        "motion and surface consumers share the same translated perpendicular displacement");
    expect(dot({ 1e20f, -1e20f, 3 }, { 1, 1, 1 }) == 3,
        "single-precision dot keeps its original left-to-right addition order");
}

int main() {
    schemaValues();
    borrowedLookup();
    sharedVectorOperations();
    std::puts("PASS: standalone reflection schema: unknown metadata, aggregate order, first field match, borrowed lookup and shared vector operations.");
}
