#include "passport_host.h"

bool passport_host_parse_role(const uint8_t *payload, size_t len, passport_host_role_t *role)
{
    if (!payload || !role) return false;
    if (len == 4 && payload[3] == '\n') len = 3;
    if (len != 3 || payload[0] != 'H' || payload[1] != ':') return false;
    switch (payload[2]) {
    case 'A': *role = PASSPORT_HOST_ROLE_AUTO; return true;
    case 'P': *role = PASSPORT_HOST_ROLE_PREFERRED; return true;
    case 'S': *role = PASSPORT_HOST_ROLE_SECONDARY; return true;
    default: return false;
    }
}

bool passport_host_accepts_takeover(passport_host_role_t active)
{
    // Only a host that knows another device is preferred leaves the door open.
    // AUTO and UNKNOWN keep first-come-first-served; PREFERRED cannot be beaten.
    return active == PASSPORT_HOST_ROLE_SECONDARY;
}

uint16_t passport_host_adv_interval(bool connected, bool fast, passport_host_role_t role,
                                    bool has_candidate, bool paused)
{
    if (!connected) return fast ? PASSPORT_ADV_FAST : PASSPORT_ADV_IDLE;
    if (has_candidate || paused || !passport_host_accepts_takeover(role)) return 0;
    return PASSPORT_ADV_TAKEOVER;
}

bool passport_host_ready(bool encrypted, bool app_attached, bool events, bool audio)
{
    return encrypted && app_attached && events && audio;
}

bool passport_host_warn(passport_host_warning_t *state, uint32_t now_ms, bool ready, bool attempted)
{
    if (ready) {
        state->last_ready_ms = now_ms;
        state->warned = false;
        return false;
    }
    if (!attempted && (state->warned || now_ms - state->last_ready_ms < PASSPORT_SETUP_TIMEOUT_MS)) {
        return false;
    }
    state->warned = true;
    return true;
}

passport_host_decision_t passport_host_arbitrate(
    passport_host_role_t active,
    passport_host_role_t candidate
)
{
    if (candidate == PASSPORT_HOST_ROLE_PREFERRED && active != PASSPORT_HOST_ROLE_PREFERRED) {
        return PASSPORT_HOST_PROMOTE_CANDIDATE;
    }
    return PASSPORT_HOST_KEEP_ACTIVE;
}
