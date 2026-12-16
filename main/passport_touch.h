#pragma once

#include <stdbool.h>
#include <stdint.h>

// Both touch layouts use a 320-unit width. Keep the round face's controls
// inside the lower chords. Coordinates are shared by rendering and hit tests.
typedef struct { int x, y, w, h; } passport_rect_t;
typedef enum {
    TOUCH_NONE, TOUCH_A, TOUCH_B, TOUCH_SETTINGS, TOUCH_THEME, TOUCH_WAKE,
} passport_key_t;

static inline passport_rect_t passport_control(bool round, passport_key_t key)
{
    if (round) {
        switch (key) {
        case TOUCH_A:        return (passport_rect_t){70, 236, 88, 38};
        case TOUCH_B:        return (passport_rect_t){162, 236, 88, 38};
        case TOUCH_SETTINGS: return (passport_rect_t){112, 277, 96, 27};
        case TOUCH_THEME:    return (passport_rect_t){42, 123, 236, 40};
        default: break;
        }
    } else {
        switch (key) {
        case TOUCH_A:        return (passport_rect_t){4, 196, 104, 42};
        case TOUCH_B:        return (passport_rect_t){212, 196, 104, 42};
        case TOUCH_SETTINGS: return (passport_rect_t){112, 196, 96, 42};
        case TOUCH_THEME:    return (passport_rect_t){10, 89, 300, 40};
        default: break;
        }
    }
    return (passport_rect_t){0, 0, 0, 0};
}

static inline passport_key_t passport_touch_key(bool round, bool settings, int x, int y)
{
    for (int k = TOUCH_A; k <= (settings ? TOUCH_THEME : TOUCH_SETTINGS); ++k) {
        passport_rect_t r = passport_control(round, (passport_key_t)k);
        if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) return (passport_key_t)k;
    }
    return TOUCH_WAKE;
}

typedef struct {
    passport_key_t key;
    uint32_t since;
    bool held;
} passport_press_t;

typedef enum { KEY_IDLE, KEY_PRESS, KEY_CLICK, KEY_HOLD, KEY_RELEASE } passport_action_t;

// Latch the first key until lift. A drag or another finger must never switch
// a private log into a conversation or leave the microphone recording.
static inline passport_action_t passport_press_update(passport_press_t *press,
                                                      passport_key_t key, uint32_t now)
{
    if (press->key == TOUCH_NONE) {
        if (key == TOUCH_NONE) return KEY_IDLE;
        *press = (passport_press_t){key, now, false};
        return KEY_PRESS;
    }
    if (key != press->key) {
        bool held = press->held;
        bool click = key == TOUCH_NONE && press->key != TOUCH_WAKE;
        press->key = key == TOUCH_NONE ? TOUCH_NONE : TOUCH_WAKE;
        press->held = false;
        if (held) return KEY_RELEASE;
        return click ? KEY_CLICK : KEY_IDLE;
    }
    if (!press->held && (key == TOUCH_A || key == TOUCH_B) && now - press->since >= 600) {
        press->held = true;
        return KEY_HOLD;
    }
    return KEY_IDLE;
}
