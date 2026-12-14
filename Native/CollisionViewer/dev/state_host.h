#pragma once

#include "state_loader.h"
#include <state_dev_config.h>

static void pollPlayerStates(const MeathookHudApi& api, PlayerStateSession& mailbox,
    const GameProfile* profile, bool available) {
    using namespace devStates;
    static Loader loader(stateDevDirectory, stateDevPublicKey, sizeof(stateDevPublicKey));
    if (!available || profile != &kProfile11) {
        if (loader.revision()) loader.close(playerStateServices, api);
        if (mailbox.active()) {
            mailbox.reset();
            if (available) api.consolePrint("%s", "Player states DEV requires retail 1.1.\n");
        }
        return;
    }
    loader.refresh(playerStateServices, GetTickCount64());
    const bool waiting = loader.busy();
    const auto request = mailbox.take();
    if (!loader.revision()) {
        if (request) {
            mailbox.finish("No module loaded.");
            api.consolePrint("%s", "Player states DEV: no valid development module.\n");
        }
        return;
    }
    Command command = Command::None;
    if (request) {
        switch (request->action) {
        case PlayerAction::Status:
            api.consolePrint("Player states DEV: revision %llu\n", loader.revision());
            command = Command::Status;
            break;
        case PlayerAction::Save: command = Command::Save; break;
        case PlayerAction::Load: command = Command::Load; break;
        }
    }
    const auto result = loader.step(playerStateServices, api, command, request ? request->slot : 0);
    if ((request || waiting) && result != Result::Pending) {
        mailbox.finish("", result == Result::Error);
        if (result == Result::Error) {
            api.consolePrint("%s", "Player states DEV: module unavailable. Check the LAB Plus log.\n");
        }
    }
}
