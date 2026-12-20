#include "passport_reminder.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static passport_reminder_result_t apply(passport_reminders_t *r, const char *line, uint32_t now, char *alert)
{
    return passport_reminder_apply(r, (const uint8_t *)line, strlen(line), now, alert, PASSPORT_REMINDER_TEXT_BYTES + 1);
}

int main(void)
{
    passport_reminders_t r = {0};
    char alert[PASSPORT_REMINDER_TEXT_BYTES + 1];
    char text[PASSPORT_REMINDER_TEXT_BYTES + 1];

    // Replace, then add. Text keeps any later bar.
    assert(apply(&r, "Z:60|15:00 产品会\n", 1000, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(apply(&r, "z:30|买牛奶|全脂\n", 1000, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(r.count == 2);
    assert(!passport_reminder_take_due(&r, 30999, text, sizeof(text)));
    assert(passport_reminder_take_due(&r, 31000, text, sizeof(text)));
    assert(strcmp(text, "买牛奶|全脂") == 0);
    assert(r.count == 1);

    // Missed both while busy: the earliest due one comes first.
    assert(apply(&r, "z:10|先\n", 1000, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(passport_reminder_take_due(&r, 90000, text, sizeof(text)));
    assert(strcmp(text, "先") == 0);
    assert(passport_reminder_take_due(&r, 90000, text, sizeof(text)));
    assert(strcmp(text, "15:00 产品会") == 0);
    assert(!passport_reminder_take_due(&r, 90000, text, sizeof(text)));

    // The millisecond counter wraps after 49 days.
    assert(apply(&r, "Z:5|wrap\n", 0xFFFFF000u, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(!passport_reminder_take_due(&r, 0xFFFFFFFFu, text, sizeof(text)));
    assert(passport_reminder_take_due(&r, 0x00000F00u, text, sizeof(text)));

    // Clear, capacity and bad input leave the schedule alone.
    assert(apply(&r, "Z:1|a\n", 0, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(apply(&r, "Z:\n", 0, alert) == PASSPORT_REMINDER_SCHEDULED);
    assert(r.count == 0);
    for (int i = 0; i < PASSPORT_REMINDER_COUNT; i++) {
        assert(apply(&r, "z:9|x\n", 0, alert) == PASSPORT_REMINDER_SCHEDULED);
    }
    assert(apply(&r, "z:9|x\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:604801|late\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:1000000|late\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:1a|bad\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:5|\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:5 no bar\n", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(apply(&r, "Z:5|no newline", 0, alert) == PASSPORT_REMINDER_REJECTED);
    assert(r.count == PASSPORT_REMINDER_COUNT);

    // Immediate alert.
    assert(apply(&r, "X:到家了：取快递\n", 0, alert) == PASSPORT_REMINDER_ALERT);
    assert(strcmp(alert, "到家了：取快递") == 0);
    assert(apply(&r, "X:\n", 0, alert) == PASSPORT_REMINDER_REJECTED);

    char long_line[PASSPORT_REMINDER_TEXT_BYTES + 16];
    memset(long_line, 'a', sizeof(long_line));
    memcpy(long_line, "X:", 2);
    long_line[2 + PASSPORT_REMINDER_TEXT_BYTES + 1] = '\n';
    assert(passport_reminder_apply(&r, (const uint8_t *)long_line, 2 + PASSPORT_REMINDER_TEXT_BYTES + 2, 0,
                                   alert, sizeof(alert)) == PASSPORT_REMINDER_REJECTED);

    puts("passport_reminder: ok");
    return 0;
}
