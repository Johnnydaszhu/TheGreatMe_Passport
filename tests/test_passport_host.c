#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "passport_host.h"

static bool parse(const char *text, passport_host_role_t *role)
{
    return passport_host_parse_role((const uint8_t *)text, strlen(text), role);
}

int main(void)
{
    passport_host_role_t role = PASSPORT_HOST_ROLE_UNKNOWN;
    assert(parse("H:P\n", &role) && role == PASSPORT_HOST_ROLE_PREFERRED);
    assert(parse("H:S\n", &role) && role == PASSPORT_HOST_ROLE_SECONDARY);
    assert(parse("H:A\n", &role) && role == PASSPORT_HOST_ROLE_AUTO);
    assert(parse("H:A", &role) && role == PASSPORT_HOST_ROLE_AUTO);

    // Board lines and malformed role lines must fall through to the board parser.
    assert(!parse("H:X\n", &role));
    assert(!parse("H:PP\n", &role));
    assert(!parse("P:42\n", &role));
    assert(!parse("H:P\nP:42\n", &role));
    assert(!passport_host_parse_role(NULL, 0, &role));

    // Only a secondary host keeps advertising for a takeover.
    assert(passport_host_accepts_takeover(PASSPORT_HOST_ROLE_SECONDARY));
    assert(!passport_host_accepts_takeover(PASSPORT_HOST_ROLE_PREFERRED));
    assert(!passport_host_accepts_takeover(PASSPORT_HOST_ROLE_AUTO));
    assert(!passport_host_accepts_takeover(PASSPORT_HOST_ROLE_UNKNOWN));

    // The preferred host wins against anyone but another preferred host.
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_SECONDARY, PASSPORT_HOST_ROLE_PREFERRED)
           == PASSPORT_HOST_PROMOTE_CANDIDATE);
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_AUTO, PASSPORT_HOST_ROLE_PREFERRED)
           == PASSPORT_HOST_PROMOTE_CANDIDATE);
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_UNKNOWN, PASSPORT_HOST_ROLE_PREFERRED)
           == PASSPORT_HOST_PROMOTE_CANDIDATE);
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_PREFERRED, PASSPORT_HOST_ROLE_PREFERRED)
           == PASSPORT_HOST_KEEP_ACTIVE);
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_SECONDARY, PASSPORT_HOST_ROLE_SECONDARY)
           == PASSPORT_HOST_KEEP_ACTIVE);
    assert(passport_host_arbitrate(PASSPORT_HOST_ROLE_SECONDARY, PASSPORT_HOST_ROLE_AUTO)
           == PASSPORT_HOST_KEEP_ACTIVE);

    // A disconnect starts fast discovery even during a previous takeover pause.
    assert(passport_host_adv_interval(false, true, PASSPORT_HOST_ROLE_UNKNOWN, false, true) == 32);
    assert(passport_host_adv_interval(false, false, PASSPORT_HOST_ROLE_UNKNOWN, false, false) == 244);
    assert(passport_host_adv_interval(true, true, PASSPORT_HOST_ROLE_SECONDARY, false, false) == 668);
    assert(passport_host_adv_interval(true, true, PASSPORT_HOST_ROLE_SECONDARY, true, false) == 0);
    assert(passport_host_adv_interval(true, true, PASSPORT_HOST_ROLE_SECONDARY, false, true) == 0);
    assert(passport_host_adv_interval(true, true, PASSPORT_HOST_ROLE_AUTO, false, false) == 0);
    assert(passport_host_adv_interval(true, false, PASSPORT_HOST_ROLE_PREFERRED, false, false) == 0);
    assert(passport_host_adv_interval(true, true, PASSPORT_HOST_ROLE_UNKNOWN, false, false) == 0);

    // QA1931 interval and timeout constraints, in the native BLE units.
    assert(PASSPORT_ITVL_MIN >= 12 && PASSPORT_ITVL_MIN % 12 == 0);
    assert(PASSPORT_ITVL_MAX >= PASSPORT_ITVL_MIN + 12);
    assert(PASSPORT_ITVL_MAX * (PASSPORT_IDLE_LATENCY + 1) <= 1600);
    assert(PASSPORT_ITVL_MAX * (PASSPORT_IDLE_LATENCY + 1) * 3 < PASSPORT_TIMEOUT * 8);
    assert(PASSPORT_IDLE_LATENCY <= 30 && PASSPORT_TIMEOUT >= 200 && PASSPORT_TIMEOUT <= 600);
    assert(passport_link_needs_update(24, 0, 72));
    assert(passport_link_needs_update(40, 0, 500));
    assert(passport_link_needs_update(24, 12, 500));
    assert(!passport_link_needs_update(24, 3, 500));
    assert(!passport_link_needs_update(24, 0, 400));

    // No OS-only connection, half-subscription or unencrypted link is usable.
    for (unsigned mask = 0; mask < 16; ++mask) {
        assert(passport_host_ready(mask & 1, mask & 2, mask & 4, mask & 8) == (mask == 15));
    }
    passport_host_warning_t warning = {0};
    assert(!passport_host_warn(&warning, 29999, false, false));
    assert(passport_host_warn(&warning, 30000, false, false));
    assert(!passport_host_warn(&warning, 90000, false, false));
    assert(passport_host_warn(&warning, 90001, false, true));
    assert(!passport_host_warn(&warning, 90002, true, false));
    assert(!passport_host_warn(&warning, 91000, false, false));
    assert(passport_host_warn(&warning, 91001, false, true));
    assert(!passport_host_warn(&warning, 135000, false, false));
    assert(!passport_host_warn(&warning, UINT32_MAX - 100, true, false));
    assert(!passport_host_warn(&warning, 12, false, false));
    assert(passport_host_warn(&warning, 30000, false, false));
    puts("passport host arbitration and link recovery tests passed");
    return 0;
}
