#pragma once

#include <cstdint>
#include <cstddef>
#include <optional>
#include <sstream>
#include <string>

namespace player11 {
// Logical idUserCmd actions. This deliberately does not include raw binds,
// dash, inventory selection, impulses, look deltas or the console.
struct HeldActions {
    static constexpr uint64_t attack = 1, attack2 = 2, mod = 4, zoom = 16, sprint = 32;
    static constexpr uint64_t jump = 1ull << 32, crouch = 1ull << 48;
    static constexpr uint64_t left = 1ull << 49, right = 1ull << 50;
    static constexpr uint64_t forward = 1ull << 51, back = 1ull << 52;
    static constexpr uint64_t weapon = attack | attack2 | mod | zoom;
    static constexpr uint64_t allowed = weapon | sprint | jump | crouch |
        left | right | forward | back;
    uint64_t buttons = 0;
    bool valid() const {
        auto both = [&](uint64_t x, uint64_t y) { return (buttons & x) && (buttons & y); };
        return !(buttons & ~allowed) && !both(left, right) && !both(forward, back) && !both(jump, crouch);
    }

    HeldActions forEquippedItem(bool confirmed) const {
        return {confirmed ? buttons : buttons & ~weapon};
    }

    std::string describe() const {
        std::string text;
        auto add = [&](uint64_t flag, const char* name) {
            if (!(buttons & flag)) return;
            if (!text.empty()) text += "+";
            text += name;
        };
        add(attack, "attack");
        add(attack2, "attack2");
        add(mod, "mod");
        add(zoom, "zoom");
        add(sprint, "sprint");
        add(jump, "jump");
        add(crouch, "crouch");
        add(left, "left");
        add(right, "right");
        add(forward, "forward");
        add(back, "back");
        return text.empty() ? "none" : text;
    }
};

struct InputSample {
    int64_t tick = 0;
    uint8_t bot = 0, inhibited = 0;
    uint8_t reserved[6]{};
    uint64_t buttons = 0;
    int8_t forward = 0, right = 0, up = 0;
    bool playable() const { return tick > 0 && !bot && !inhibited; }
    HeldActions held() const {
        using H = HeldActions;
        auto bits = buttons & H::allowed;
        // A direction flag alone can survive movement inhibition. A stick
        // deflection alone is not a held keyboard action either.
        auto axis = [&](int8_t value, uint64_t positive, uint64_t negative) {
            if (value <= 0) bits &= ~positive;
            if (value >= 0) bits &= ~negative;
        };
        axis(forward, H::forward, H::back);
        axis(right, H::right, H::left);
        axis(up, H::jump, H::crouch);
        return {bits};
    }
};
static_assert(offsetof(InputSample, buttons) == 16 && offsetof(InputSample, up) == 26);

// One pending continuation, never serialized. Keep the saved game deadline
// through normal updates, and cancel on a gap or a live press. The time
// limit bounds unattended input even for a corrupt, far-future deadline.
struct PendingHold {
    unsigned slot = 0;
    int64_t last = 0, due = 0;
    int mode = 0;

    bool take(int64_t now, int liveMode, bool permitted) {
        if (!slot) return false;
        if (!permitted || liveMode != mode || last < 0 || now < last || now - last > 150000 ||
            (due > last && due - last > 2000000)) {
            *this = {};
            return false;
        }
        if (now == last) return false;
        last = now;
        if (now < due) return false;
        *this = {};
        return true;
    }
};

struct HoldSession {
    std::optional<bool> requested;
    HeldActions active;
    std::string outcome = "idle";
    bool first = false;
    bool enabled() const { return requested.value_or(false); }
    void clear(const char* reason) {
        active = {};
        first = false;
        outcome = reason;
    }
    void set(std::optional<bool> next) {
        if (next != requested) clear(next.value_or(false) ? "awaiting load" : "idle");
        requested = next;
    }
    void begin(const std::optional<HeldActions>& saved) {
        clear("idle");
        if (!enabled()) return;
        if (!saved || !saved->valid()) return clear("no input in slot");
        active = *saved;
        first = active.buttons != 0;
        outcome = active.buttons ? "pending" : "nothing held";
    }
    // Merge once per freshly generated command. The first matching physical
    // press takes ownership, so its release is handled by the engine. Opposite
    // movement and analog input take over the entire axis independently.
    static InputSample overlay(HeldActions& held, InputSample live) {
        using H = HeldActions;
        if (live.bot || live.inhibited || !held.valid()) {
            held = {};
            return live;
        }
        auto& bits = held.buttons;
        bits &= ~live.buttons;
        auto axis = [&](int8_t& value, uint64_t positive, uint64_t negative) {
            if (value || (live.buttons & (positive | negative))) bits &= ~(positive | negative);
            if (bits & positive) value = 127;
            if (bits & negative) value = -127;
        };
        axis(live.forward, H::forward, H::back);
        axis(live.right, H::right, H::left);
        axis(live.up, H::jump, H::crouch);
        live.buttons |= bits;
        return live;
    }
    InputSample merge(InputSample live) {
        if (!active.buttons) return live;
        if (!enabled() || !live.playable()) {
            clear("cancelled");
            return live;
        }
        live = overlay(active, live);
        if (!active.buttons) clear("live control");
        return live;
    }
    std::string status() const {
        std::string value = requested ? (*requested ? "1" : "0") : "unavailable";
        return "hold requested=" + value + " active=" + active.describe() + " (" + outcome + ")";
    }
};
}
