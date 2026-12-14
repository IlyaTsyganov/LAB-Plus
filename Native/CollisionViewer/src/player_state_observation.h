#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

namespace player11 {
// Bound a compound observation to one callback, then verify every scalar
// against the same addresses before using the result.
template<class Memory>
struct StateObservation {
    const Memory& memory;
    struct Read {
        uintptr_t address;
        uint64_t bits;
        bool (*check)(const Memory&, uintptr_t, uint64_t);
    };
    mutable std::vector<Read> reads;

    template<class T>
    bool get(uintptr_t address, T& value) const {
        static_assert(sizeof(T) <= sizeof(uint64_t));
        if (reads.size() >= 32768 || !memory.get(address, value)) return false;
        uint64_t bits = 0;
        std::memcpy(&bits, &value, sizeof(T));
        reads.push_back({address, bits, [](const Memory& source, uintptr_t at, uint64_t expected) {
            T now{};
            return source.get(at, now) && std::memcmp(&now, &expected, sizeof(T)) == 0;
        }});
        return true;
    }

    bool unchanged() const {
        for (const auto& read : reads) if (!read.check(memory, read.address, read.bits)) return false;
        return true;
    }
};
}
