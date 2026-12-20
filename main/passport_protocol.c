#include "passport_protocol.h"

#include <string.h>

static bool parse_progress(const uint8_t *text, size_t len, uint8_t *value)
{
    if (!text || !value || len == 0 || len > 3) return false;
    unsigned parsed = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] < '0' || text[i] > '9') return false;
        parsed = parsed * 10U + (unsigned)(text[i] - '0');
    }
    if (parsed > 100U) return false;
    *value = (uint8_t)parsed;
    return true;
}

static bool parse_task_count(const uint8_t *text, size_t len, uint8_t *value)
{
    if (!text || !value || len != 1 || text[0] < '0' || text[0] > '0' + PASSPORT_BOARD_TASK_COUNT) {
        return false;
    }
    *value = (uint8_t)(text[0] - '0');
    return true;
}

static bool copy_text(char *dst, const uint8_t *src, size_t len)
{
    if (!dst || !src || len > PASSPORT_BOARD_TEXT_CAP) return false;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}

static bool copy_host_name(char *dst, const uint8_t *src, size_t len)
{
    if (!dst || !src || len > PASSPORT_HOST_NAME_CAP) return false;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}

static int hex_digit(uint8_t c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool parse_theme_color(
    const uint8_t *text,
    size_t len,
    passport_theme_color_state_t *state,
    uint32_t *color
)
{
    if (!state || !color) return false;
    if (len == 0) {
        *state = PASSPORT_THEME_COLOR_NONE;
        *color = 0;
        return true;
    }
    if (!text || len != 6) return false;
    uint32_t parsed = 0;
    for (size_t i = 0; i < len; i++) {
        int digit = hex_digit(text[i]);
        if (digit < 0) return false;
        parsed = (parsed << 4) | (uint32_t)digit;
    }
    *state = PASSPORT_THEME_COLOR_CUSTOM;
    *color = parsed;
    return true;
}

static bool copy_dialogue_text(char *dst, const uint8_t *src, size_t len)
{
    if (!dst || !src || len > PASSPORT_DIALOGUE_TEXT_CAP) return false;
    memcpy(dst, src, len);
    dst[len] = '\0';
    return true;
}

static bool parse_dialogue_status(
    const uint8_t *text,
    size_t len,
    passport_dialogue_status_t *status
)
{
    if (!text || !status || len != 1) return false;
    switch (text[0]) {
    case 'I': *status = PASSPORT_DIALOGUE_IDLE; break;
    case 'T': *status = PASSPORT_DIALOGUE_TRANSCRIBING; break;
    case 'H': *status = PASSPORT_DIALOGUE_THINKING; break;
    case 'A': *status = PASSPORT_DIALOGUE_ANSWERED; break;
    case 'E': *status = PASSPORT_DIALOGUE_ERROR; break;
    default: return false;
    }
    return true;
}

static bool parse_language(const uint8_t *text, size_t len, passport_language_t *language)
{
    if (!text || !language || len == 0) return false;
    if (len == 7 && memcmp(text, "zh-Hans", len) == 0) {
        *language = PASSPORT_LANGUAGE_ZH_HANS;
    } else if (len == 7 && memcmp(text, "zh-Hant", len) == 0) {
        *language = PASSPORT_LANGUAGE_ZH_HANT;
    } else if (len == 2 && memcmp(text, "en", len) == 0) {
        *language = PASSPORT_LANGUAGE_EN;
    } else if (len == 2 && memcmp(text, "es", len) == 0) {
        *language = PASSPORT_LANGUAGE_ES;
    } else if (len == 2 && memcmp(text, "fr", len) == 0) {
        *language = PASSPORT_LANGUAGE_FR;
    } else if (len == 2 && memcmp(text, "de", len) == 0) {
        *language = PASSPORT_LANGUAGE_DE;
    } else if (len == 2 && memcmp(text, "ko", len) == 0) {
        *language = PASSPORT_LANGUAGE_KO;
    } else if (len == 2 && memcmp(text, "ja", len) == 0) {
        *language = PASSPORT_LANGUAGE_JA;
    } else {
        return false;
    }
    return true;
}

bool passport_insight_apply(passport_insight_t *insight, const uint8_t *payload, size_t len)
{
    if (!insight || !payload || len < 3 || payload[1] != ':' || payload[len - 1] != '\n') return false;
    const size_t bytes = len - 3;
    if (bytes > PASSPORT_INSIGHT_PAGE_BYTES || memchr(payload + 2, '\0', bytes)) return false;
    if (payload[0] == 'I') {
        insight->synced = true;
        insight->index = 0;
        insight->count = 0;
        if (!bytes) return true;
    } else if (payload[0] != 'i' || !bytes || !insight->count || insight->count >= PASSPORT_INSIGHT_PAGE_COUNT) {
        return false;
    }
    char *page = insight->pages[insight->count++];
    memcpy(page, payload + 2, bytes);
    page[bytes] = '\0';
    return true;
}

void passport_insight_next(passport_insight_t *insight)
{
    if (insight && insight->count) insight->index = (insight->index + 1) % insight->count;
}

unsigned passport_next_goal(unsigned scope)
{
    // Localized titles are stored as week, month, year. Start on this week.
    return scope == 0 ? 2 : scope - 1;
}

bool passport_dialogue_expire(passport_board_t *board, uint32_t elapsed_ms, bool disconnected)
{
    if (!board) return false;
    uint32_t limit_ms;
    switch (board->dialogue_status) {
    case PASSPORT_DIALOGUE_TRANSCRIBING: limit_ms = 30000; break;
    case PASSPORT_DIALOGUE_THINKING: limit_ms = 60000; break;
    default: return false;
    }
    if (!disconnected && elapsed_ms < limit_ms) return false;
    board->dialogue_status = PASSPORT_DIALOGUE_ERROR;
    return true;
}

bool passport_board_apply(passport_board_t *board, const uint8_t *payload, size_t len)
{
    if (!board || !payload || len == 0 || len > PASSPORT_BOARD_PAYLOAD_CAP) return false;

    passport_board_t next = *board;
    bool changed = false;
    size_t start = 0;

    while (start < len) {
        size_t end = start;
        while (end < len && payload[end] != '\n') end++;
        size_t line_len = end - start;
        if (line_len > 0) {
            if (line_len < 2 || payload[start + 1] != ':') return false;
            const uint8_t *value = payload + start + 2;
            size_t value_len = line_len - 2;
            switch (payload[start]) {
            case 'P':
                if (!parse_progress(value, value_len, &next.progress)) return false;
                changed = true;
                break;
            case 'Y':
                if (!copy_text(next.year_goal, value, value_len)) return false;
                changed = true;
                break;
            case 'M':
                if (!copy_text(next.month_goal, value, value_len)) return false;
                changed = true;
                break;
            case 'W':
            case 'G': // Legacy iPhone build: G was the weekly goal.
                if (!copy_text(next.week_goal, value, value_len)) return false;
                changed = true;
                break;
            case 'C': {
                uint8_t count;
                if (!parse_task_count(value, value_len, &count)) return false;
                next.task_count = count;
                for (uint8_t i = count; i < PASSPORT_BOARD_TASK_COUNT; i++) {
                    next.tasks[i].text[0] = '\0';
                    next.tasks[i].status = PASSPORT_TASK_TODO;
                }
                changed = true;
                break;
            }
            case 'U':
                if (!copy_text(next.user_name, value, value_len)) return false;
                changed = true;
                break;
            case 'L':
                if (!parse_language(value, value_len, &next.language)) return false;
                changed = true;
                break;
            case 'D':
                if (!copy_host_name(next.host_name, value, value_len)) return false;
                changed = true;
                break;
            case 'K':
                if (!parse_theme_color(value, value_len, &next.theme_color_state, &next.theme_color)) {
                    return false;
                }
                changed = true;
                break;
            case 'Q':
                if (!copy_dialogue_text(next.dialogue_user, value, value_len)) return false;
                if (value_len) next.dialogue_answer[0] = '\0';
                changed = true;
                break;
            case 'A':
                if (!copy_dialogue_text(next.dialogue_answer, value, value_len)) return false;
                // A: and S:A are separate writes. The answer itself ends the wait.
                if (value_len) next.dialogue_status = PASSPORT_DIALOGUE_ANSWERED;
                changed = true;
                break;
            case 'S':
                if (!parse_dialogue_status(value, value_len, &next.dialogue_status)) return false;
                changed = true;
                break;
            case 'N': // Legacy iPhone build: N was the single current task.
                if (!copy_text(next.tasks[0].text, value, value_len)) return false;
                next.tasks[0].status = PASSPORT_TASK_TODO;
                if (next.task_count == 0) next.task_count = 1;
                changed = true;
                break;
            default:
                if (payload[start] < '0' || payload[start] >= '0' + PASSPORT_BOARD_TASK_COUNT) {
                    return false;
                }
                if (value_len < 1) return false;
                uint8_t task_index = (uint8_t)(payload[start] - '0');
                switch (value[0]) {
                case 'O': next.tasks[task_index].status = PASSPORT_TASK_TODO; break;
                case 'B': next.tasks[task_index].status = PASSPORT_TASK_BLOCKED; break;
                case 'D': next.tasks[task_index].status = PASSPORT_TASK_DONE; break;
                default: return false;
                }
                if (!copy_text(next.tasks[task_index].text, value + 1, value_len - 1)) return false;
                if (next.task_count <= task_index) next.task_count = task_index + 1;
                changed = true;
                break;
            }
        }
        start = end + 1;
    }

    if (!changed) return false;
    *board = next;
    return true;
}
