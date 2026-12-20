#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PASSPORT_BOARD_TEXT_CAP 96
#define PASSPORT_DIALOGUE_TEXT_CAP 192
#define PASSPORT_BOARD_PAYLOAD_CAP 240
#define PASSPORT_BOARD_TASK_COUNT 5
#define PASSPORT_HOST_NAME_CAP 16

typedef enum {
    PASSPORT_TASK_TODO = 0,
    PASSPORT_TASK_BLOCKED,
    PASSPORT_TASK_DONE,
} passport_task_status_t;

typedef struct {
    passport_task_status_t status;
    char text[PASSPORT_BOARD_TEXT_CAP + 1];
} passport_task_t;

typedef enum {
    PASSPORT_DIALOGUE_IDLE = 0,
    PASSPORT_DIALOGUE_TRANSCRIBING,
    PASSPORT_DIALOGUE_THINKING,
    PASSPORT_DIALOGUE_ANSWERED,
    PASSPORT_DIALOGUE_ERROR,
} passport_dialogue_status_t;

typedef enum {
    PASSPORT_LANGUAGE_ZH_HANS = 0,
    PASSPORT_LANGUAGE_ZH_HANT,
    PASSPORT_LANGUAGE_EN,
    PASSPORT_LANGUAGE_ES,
    PASSPORT_LANGUAGE_FR,
    PASSPORT_LANGUAGE_DE,
    PASSPORT_LANGUAGE_KO,
    PASSPORT_LANGUAGE_JA,
} passport_language_t;

// Theme color pushed by the app. UNSET means no K: line arrived since boot, so
// the device keeps whatever theme the user picked on it.
typedef enum {
    PASSPORT_THEME_COLOR_UNSET = 0,
    PASSPORT_THEME_COLOR_NONE,
    PASSPORT_THEME_COLOR_CUSTOM,
} passport_theme_color_state_t;

typedef struct {
    passport_language_t language;
    uint8_t progress;
    char year_goal[PASSPORT_BOARD_TEXT_CAP + 1];
    char month_goal[PASSPORT_BOARD_TEXT_CAP + 1];
    char week_goal[PASSPORT_BOARD_TEXT_CAP + 1];
    uint8_t task_count;
    passport_task_t tasks[PASSPORT_BOARD_TASK_COUNT];
    passport_dialogue_status_t dialogue_status;
    char user_name[PASSPORT_BOARD_TEXT_CAP + 1];
    char dialogue_user[PASSPORT_DIALOGUE_TEXT_CAP + 1];
    char dialogue_answer[PASSPORT_DIALOGUE_TEXT_CAP + 1];
    // The connected host's device type, such as "iPhone" or "Mac".
    char host_name[PASSPORT_HOST_NAME_CAP + 1];
    passport_theme_color_state_t theme_color_state;
    uint32_t theme_color; // 0xRRGGBB when theme_color_state is CUSTOM
} passport_board_t;

// Cached separately: the transactional board parser also runs on NimBLE's stack.
#define PASSPORT_INSIGHT_PAGE_BYTES 144
#define PASSPORT_INSIGHT_PAGE_COUNT 32
typedef struct {
    char pages[PASSPORT_INSIGHT_PAGE_COUNT][PASSPORT_INSIGHT_PAGE_BYTES + 1];
    uint8_t count;
    uint8_t index;
    bool synced;
} passport_insight_t;

// I: replaces the insight (empty clears it), i: appends a page.
bool passport_insight_apply(passport_insight_t *insight, const uint8_t *payload, size_t len);
void passport_insight_next(passport_insight_t *insight);
unsigned passport_next_goal(unsigned scope);

// Release an abandoned wait without discarding the conversation or dropping BLE.
bool passport_dialogue_expire(passport_board_t *board, uint32_t elapsed_ms, bool disconnected);

// Apply one UTF-8 board update sent by TheGreatMe. The compact wire format is:
//   P:<0-100>\nY:<year goal>\nM:<month goal>\nW:<week goal>\n
//   C:<0-5>\n0:<O|B|D><task text>\n ... 4:<O|B|D><task text>\n
//   U:<user name>\nL:<zh-Hans|zh-Hant|en|es|fr|de|ko|ja>\n
//   Q:<latest user text>\nA:<latest HQ answer>\nS:<I|T|H|A|E>\n
//   D:<host device, e.g. iPhone or Mac>\nK:<RRGGBB theme color, empty clears>\n
// Fields may be omitted for partial updates. Invalid input leaves board unchanged.
bool passport_board_apply(passport_board_t *board, const uint8_t *payload, size_t len);

#ifdef __cplusplus
}
#endif
