#pragma once

#include "../src/meathook_api.h"
#include "../src/player_state_services.h"
#include <cstddef>
#include <cstdint>
#include <type_traits>

// The resident layer owns Meathook callbacks and image swaps. Module entry
// points run synchronously. An optional 1.1 input adapter must keep its code
// resident, use no session pointers and retire before transfer or shutdown.
namespace devStates {
constexpr uint32_t apiVersion = 0x4c500101;
constexpr uint32_t maxTransferBytes = 128 * 1024;
enum class Command : uint32_t { None, Save, Load, Status };
enum class Result : uint32_t { Idle, Pending, Error };
using Services = PlayerStateServices;
struct Module {
    uint32_t version;
    uint32_t size;
    uint64_t revision;
    Result (*step)(const Services*, const MeathookHudApi*, Command, unsigned, bool) noexcept;
    bool (*copyOut)(unsigned char*, uint32_t, uint32_t*) noexcept;
    bool (*copyIn)(const unsigned char*, uint32_t) noexcept;
};
using GetModule = const Module* (*)() noexcept;
static_assert(std::is_standard_layout_v<Module> && sizeof(Module) == 40);
}
