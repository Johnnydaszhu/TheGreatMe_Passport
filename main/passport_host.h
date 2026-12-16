#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The Passport speaks to one TheGreatMe host at a time. A host declares how
// the user ranked it right after connecting, before enabling notifications:
//   H:P\n  this device is the user's preferred host
//   H:S\n  another device is preferred
//   H:A\n  no preference: whichever host connects first keeps the Passport
// A host that never declares (an app that predates this line) stays UNKNOWN
// and behaves like before: it keeps the Passport until it disconnects.
typedef enum {
    PASSPORT_HOST_ROLE_UNKNOWN = 0,
    PASSPORT_HOST_ROLE_AUTO,
    PASSPORT_HOST_ROLE_PREFERRED,
    PASSPORT_HOST_ROLE_SECONDARY,
} passport_host_role_t;

typedef enum {
    PASSPORT_HOST_KEEP_ACTIVE = 0,
    PASSPORT_HOST_PROMOTE_CANDIDATE,
} passport_host_decision_t;

// ATT application error returned to a second host that may not take over.
#define PASSPORT_HOST_BUSY_ATT_ERROR 0x80

// Returns true when payload is exactly one role line and stores its role.
bool passport_host_parse_role(const uint8_t *payload, size_t len, passport_host_role_t *role);

// Whether the Passport keeps advertising while this role holds it, so the
// preferred host can still reach it and take over.
bool passport_host_accepts_takeover(passport_host_role_t active);

// GAP advertising intervals in 0.625 ms units (Apple QA1931). Zero is silent.
#define PASSPORT_ADV_FAST 32      // 20 ms
#define PASSPORT_ADV_IDLE 244     // 152.5 ms
#define PASSPORT_ADV_TAKEOVER 668 // 417.5 ms
#define PASSPORT_FAST_WINDOW_MS 30000
#define PASSPORT_SETUP_TIMEOUT_MS 30000
#define PASSPORT_RESUBSCRIBE_MS 10000

// A short connection interval for voice. The peripheral can skip three
// idle connection events without renegotiating the link on each keypress.
#define PASSPORT_ITVL_MIN 12U  // 1.25 ms units
#define PASSPORT_ITVL_MAX 24U
#define PASSPORT_IDLE_LATENCY 3U
#define PASSPORT_TIMEOUT 500U  // 10 ms units

static inline bool passport_link_needs_update(uint16_t interval, uint16_t latency, uint16_t timeout)
{
    // Accept a central's lower latency. Do not chase power savings with
    // repeated requests if the phone already gave us a good link.
    return interval > PASSPORT_ITVL_MAX || latency > PASSPORT_IDLE_LATENCY || timeout < 400U;
}

uint16_t passport_host_adv_interval(bool connected, bool fast, passport_host_role_t role,
                                    bool has_candidate, bool paused);

// Restored subscriptions alone do not prove the app attached to this link.
bool passport_host_ready(bool encrypted, bool app_attached, bool events, bool audio);

// One automatic warning per outage. A deliberate key press gets immediate feedback.
typedef struct {
    uint32_t last_ready_ms;
    bool warned;
} passport_host_warning_t;
bool passport_host_warn(passport_host_warning_t *state, uint32_t now_ms, bool ready, bool attempted);

// Decide what happens when a second host declares its role.
passport_host_decision_t passport_host_arbitrate(
    passport_host_role_t active,
    passport_host_role_t candidate
);

#ifdef __cplusplus
}
#endif
