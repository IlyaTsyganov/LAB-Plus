// Private developer build. Reuse the production readers and placement path.
// No Vulkan exports or Meathook registrations. The optional one-command
// input adapter pins its own code before arming and retires before handoff.
#define LABPLUS_STATE_MODULE
#include "../src/vulkan_layer.cpp"
#include "state_transfer.h"

namespace devStates {
static auto running = std::make_unique<PlayerStateSession>();
static bool exported = false;
// A deferred load can start on a later callback without a command. Only
// report Pending when the resident host still holds a corresponding request.
static bool hostLoad = false;

static Result step(const Services* services, const MeathookHudApi* api, Command command,
    unsigned slot, bool available) noexcept {
    try {
        if (!api || !services || !services->clear || !services->preview || !services->log ||
            !services->idle || !api->consolePrint) return Result::Error;
        auto& session = *running;
        exported = false;
        if (!available) {
            player11::frameInput.retire();
            player11::holdSwitch.sample(false);
            session.reset();
            hostLoad = false;
            services->clear();
            return Result::Idle;
        }
        if (command != Command::None) {
            PlayerAction action;
            switch (command) {
            case Command::Save: action = PlayerAction::Save; break;
            case Command::Load: action = PlayerAction::Load; break;
            case Command::Status: action = PlayerAction::Status; break;
            default: return Result::Error;
            }
            if (session.request({action, slot})) {
                hostLoad = action == PlayerAction::Load;
            } else if (session.hasRequest()) {
                api->consolePrint("%s", "Player state operation busy.\n");
            } else {
                return Result::Error;
            }
        }
        stepPlayerStates(*api, session, &kProfile11, true, *services);
        if (!session.pending()) hostLoad = false;
        return hostLoad ? Result::Pending : Result::Idle;
    } catch (...) {
        player11::frameInput.retire();
        return Result::Error;
    }
}

static bool copyOut(unsigned char* out, uint32_t n, uint32_t* length) noexcept {
    try {
        player11::frameInput.retire();
        running->input.clear("module change");
        exported = Transfer::save(*running, out, n, length);
        return exported;
    } catch (...) {
        return false;
    }
}

static bool copyIn(const unsigned char* in, uint32_t n) noexcept {
    try {
        // An explicitly used input producer is resident until process exit.
        // On rollback, replace its retired session only after a complete import.
        if (!exported && (running->active() || running->blocked())) return false;
        auto candidate = std::make_unique<PlayerStateSession>();
        if (!Transfer::restore(*candidate, in, n)) return false;
        running.swap(candidate);
        exported = hostLoad = false;
        return true;
    } catch (...) {
        return false;
    }
}
}

extern "C" __declspec(dllexport) const devStates::Module* LabPlusPlayerStateModule() noexcept {
    static const devStates::Module module{devStates::apiVersion, sizeof(devStates::Module), LABPLUS_STATE_REVISION,
        devStates::step, devStates::copyOut, devStates::copyIn};
    return &module;
}
