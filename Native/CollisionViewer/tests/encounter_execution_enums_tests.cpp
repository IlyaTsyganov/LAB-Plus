#include "../src/encounter_execution_enums.h"
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <unordered_map>

static void check(bool passed, const char* message) {
    if (!passed) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}

struct EnumMemory {
    std::unordered_map<uintptr_t, unsigned char> bytes;
    template<class T> void put(uintptr_t address, const T& value) {
        const auto* source = reinterpret_cast<const unsigned char*>(&value);
        for (size_t index = 0; index < sizeof(T); ++index) bytes[address + index] = source[index];
    }
    void text(uintptr_t address, const char* value) {
        for (size_t index = 0; index <= std::strlen(value); ++index) put(address + index, value[index]);
    }
    template<class T> bool get(uintptr_t address, T& value) const {
        auto* destination = reinterpret_cast<unsigned char*>(&value);
        for (size_t index = 0; index < sizeof(T); ++index) {
            const auto found = bytes.find(address + index);
            if (found == bytes.end()) return false;
            destination[index] = found->second;
        }
        return true;
    }
};

template<size_t Count>
static void populate(EnumMemory& memory, uintptr_t base, uintptr_t recordRva, uintptr_t tableRva,
    const char* name, uint64_t flags, uint32_t tag, const EncounterExecutionEnumSymbol (&symbols)[Count]) {
    uintptr_t names = base + tableRva + 0x10000;
    memory.put(base + recordRva, names);
    memory.text(names, name);
    memory.put(base + recordRva + 8, flags);
    memory.put(base + recordRva + 16, tag);
    memory.put(base + recordRva + 20, uint32_t(Count));
    memory.put(base + recordRva + 24, base + tableRva);
    for (size_t index = 0; index < Count; ++index) {
        const auto symbol = names + (index + 1) * 128;
        memory.put(base + tableRva + index * 16, symbol);
        memory.put(base + tableRva + index * 16 + 8, symbols[index].value);
        memory.text(symbol, symbols[index].name);
    }
}

int main() {
    constexpr uintptr_t base = 0x180000000ULL;
    EnumMemory memory;
    populate(memory, base, 0x3A29228, 0x3A3B780, "eEncounterSpawnType_t", 0x80000, 7, encounterSpawnSymbols);
    populate(memory, base, 0x3A2CAB8, 0x3A33940, "encounterLogicOperator_t", 0x70000, 4, encounterLogicSymbols);
    populate(memory, base, 0x3A29250, 0x3A3CC20, "eEncounterEventFlags_t", 0x70000, 4, encounterEventFlagSymbols);
    populate(memory, base, 0x3A25060, 0x3A4ABF0, "socialEmotion_t", 0x0, 4, encounterEmotionSymbols);
    const auto values = encounterExecutionEnums(memory, base);
    check(values.size() == 64, "complete relocated enum catalogs");
    check(values[4].symbol == "ENCOUNTER_SPAWN_IMP" && values[4].value == 8 &&
        values[37].value == 4294967296ULL && values[38].value == 0x8000000000000000ULL,
        "enum masks retain all 64 bits, including ANY and the high bit");
    check(encounterExecutionEnums(memory, base + 0x1000).empty(), "wrong image base does not guess records");
    auto mutated = memory;
    mutated.put(base + 0x3A3B780 + 4 * 16 + 8, uint64_t(9));
    check(encounterExecutionEnums(mutated, base).size() == 25, "changed value withdraws the whole affected type");
    mutated = memory;
    mutated.put(base + 0x3A29228 + 20, uint32_t(100000));
    check(encounterExecutionEnums(mutated, base).size() == 25, "unbounded metadata count rejected");
    mutated = memory;
    mutated.put(base + 0x3A2CAB8 + 24, base + 0x3A33948);
    check(encounterExecutionEnums(mutated, base).size() == 61, "changed table address rejected");
    mutated = memory;
    uintptr_t name = 0;
    check(mutated.get(base + 0x3A3B780, name), "synthetic symbol address");
    mutated.bytes.erase(name + 1);
    check(encounterExecutionEnums(mutated, base).size() == 25, "partial symbol read cannot publish exact values");
    std::cout << "PASS: encounter execution enum identity, 64-bit masks, ASLR, mutation and unavailable reads.\n";
}
