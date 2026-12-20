#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Reminders the user asked TheGreatMe for. The app sends the next ones ahead
// of time, so the Passport chimes on its own even while the phone sleeps or
// the link is down. Times are relative seconds: the Passport has no clock.
#define PASSPORT_REMINDER_COUNT 8
#define PASSPORT_REMINDER_TEXT_BYTES 120
// A week ahead: the crystal drifts only seconds, and int32 wrap math holds 24 days.
#define PASSPORT_REMINDER_MAX_DELAY_S 604800U

typedef struct {
    uint32_t due_ms;
    char text[PASSPORT_REMINDER_TEXT_BYTES + 1];
} passport_reminder_t;

typedef struct {
    passport_reminder_t items[PASSPORT_REMINDER_COUNT];
    uint8_t count;
} passport_reminders_t;

typedef enum {
    PASSPORT_REMINDER_REJECTED = 0,
    PASSPORT_REMINDER_SCHEDULED,
    PASSPORT_REMINDER_ALERT,
} passport_reminder_result_t;

// One line per write:
//   Z:\n                     clears the schedule
//   Z:<seconds>|<text>\n     replaces the schedule with this reminder
//   z:<seconds>|<text>\n     adds a reminder
//   X:<text>\n               alerts now; the text is copied to alert
// now_ms is a free-running millisecond counter; comparisons survive wrap.
passport_reminder_result_t passport_reminder_apply(
    passport_reminders_t *reminders,
    const uint8_t *payload,
    size_t len,
    uint32_t now_ms,
    char *alert,
    size_t alert_cap
);

// Removes the earliest due reminder and copies its text.
bool passport_reminder_take_due(passport_reminders_t *reminders, uint32_t now_ms, char *text, size_t cap);

#ifdef __cplusplus
}
#endif
