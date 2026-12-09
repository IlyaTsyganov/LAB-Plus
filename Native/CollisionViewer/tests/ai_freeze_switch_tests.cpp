#include "../src/ai_freeze_switch.h"
#include <cstdio>
#include <cstdlib>

static void check(bool valid, const char* message) {
    if (!valid) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
int main() {
    AiFreezeSwitchPolicy policy;
    check(!policy.observe(0, true), "process default OFF never queues an unsolicited change");
    check(policy.observe(1, true) == 1, "native engine toggle requests ON");
    check(!policy.observe(1, true), "an unchanged engine value is not replayed");
    AiFreezeSwitchFeedback waiting{true, false, true, false, "waiting for advancing gameplay"};
    check(policy.feedback(waiting, true) == 1 && policy.status().find("observed=no") != std::string::npos &&
        policy.status().find("pending=yes") != std::string::npos, "pending ON remains requested ON without claiming observed freeze");
    check(policy.feedback({true, true, false, false, "both gates observed"}, true) == 1 &&
        policy.status().find("observed=yes") != std::string::npos, "observed feedback is separate from the requested value");
    check(policy.observe(0, true) == 0, "second native toggle requests OFF");
    check(policy.feedback({false, false, true, false, "restoring owned gates"}, true) == 0 &&
        policy.status().find("pending=yes") != std::string::npos, "pending restoration does not re-enable the requested switch");
    check(policy.observe(1, true) == 1, "explicit ON after restoration is a new request");
    check(policy.feedback({false, false, false, true, "unsupported gate consumer"}, true) == 0 &&
        policy.status().find("failed=yes") != std::string::npos, "refused ON resets the native request and exposes failure");
    policy.mirrored(0);
    check(!policy.observe(0, true), "automatic OFF acknowledgement cannot echo another request");
    check(policy.observe(1, false) == 0 && policy.feedback(waiting, false) == 0,
        "companion loss never queues ON and resets the process-local input");
    policy.mirrored(0);
    check(!policy.observe(2, true) && !policy.observe(-1, true), "invalid boolean storage is not interpreted as an AI request");
    check(!policy.observe(0, true), "reconnection cannot revive a previous ON request");
    std::puts("PASS: transient native AI switch requests, observed/pending/failed feedback, automatic OFF and no echo.");
}
