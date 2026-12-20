#include "passport_reminder.h"

#include <string.h>

static bool copy_text(char *destination, size_t cap, const uint8_t *text, size_t len)
{
    if (!destination || len == 0 || len > PASSPORT_REMINDER_TEXT_BYTES || len >= cap) return false;
    if (memchr(text, '\0', len) || memchr(text, '\n', len)) return false;
    memcpy(destination, text, len);
    destination[len] = '\0';
    return true;
}

static bool parse_seconds(const uint8_t *value, size_t len, uint32_t *seconds)
{
    if (len == 0 || len > 6) return false;
    uint32_t result = 0;
    for (size_t i = 0; i < len; i++) {
        if (value[i] < '0' || value[i] > '9') return false;
        result = result * 10U + (uint32_t)(value[i] - '0');
    }
    if (result > PASSPORT_REMINDER_MAX_DELAY_S) return false;
    *seconds = result;
    return true;
}

passport_reminder_result_t passport_reminder_apply(
    passport_reminders_t *reminders,
    const uint8_t *payload,
    size_t len,
    uint32_t now_ms,
    char *alert,
    size_t alert_cap
)
{
    if (!reminders || !payload || len < 3 || payload[1] != ':' || payload[len - 1] != '\n') {
        return PASSPORT_REMINDER_REJECTED;
    }
    const uint8_t *value = payload + 2;
    size_t value_len = len - 3;

    if (payload[0] == 'X') {
        return copy_text(alert, alert_cap, value, value_len) ? PASSPORT_REMINDER_ALERT : PASSPORT_REMINDER_REJECTED;
    }
    if (payload[0] != 'Z' && payload[0] != 'z') return PASSPORT_REMINDER_REJECTED;
    if (payload[0] == 'Z' && value_len == 0) {
        reminders->count = 0;
        return PASSPORT_REMINDER_SCHEDULED;
    }

    const uint8_t *bar = memchr(value, '|', value_len);
    if (!bar) return PASSPORT_REMINDER_REJECTED;
    uint32_t seconds;
    if (!parse_seconds(value, (size_t)(bar - value), &seconds)) return PASSPORT_REMINDER_REJECTED;

    passport_reminder_t entry;
    const uint8_t *text = bar + 1;
    if (!copy_text(entry.text, sizeof(entry.text), text, value_len - (size_t)(text - value))) {
        return PASSPORT_REMINDER_REJECTED;
    }
    entry.due_ms = now_ms + seconds * 1000U;

    if (payload[0] == 'Z') {
        reminders->count = 0;
    } else if (reminders->count >= PASSPORT_REMINDER_COUNT) {
        return PASSPORT_REMINDER_REJECTED;
    }
    reminders->items[reminders->count++] = entry;
    return PASSPORT_REMINDER_SCHEDULED;
}

bool passport_reminder_take_due(passport_reminders_t *reminders, uint32_t now_ms, char *text, size_t cap)
{
    if (!reminders || !text || cap == 0) return false;
    int best = -1;
    int32_t best_late = 0;
    for (uint8_t i = 0; i < reminders->count; i++) {
        int32_t late = (int32_t)(now_ms - reminders->items[i].due_ms);
        if (late < 0) continue;
        if (best < 0 || late > best_late) {
            best = i;
            best_late = late;
        }
    }
    if (best < 0) return false;
    size_t len = strlen(reminders->items[best].text);
    if (len >= cap) len = cap - 1;
    memcpy(text, reminders->items[best].text, len);
    text[len] = '\0';
    reminders->count--;
    if ((uint8_t)best != reminders->count) {
        reminders->items[best] = reminders->items[reminders->count];
    }
    return true;
}
