#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "passport_protocol.h"

static void test_dialogue_recovery(void)
{
    passport_board_t board = {0};
    const char question[] = "Q:第二个问题\nS:H\n";
    const char answer[] = "A:这是回复\n";
    const char denied[] = "A:请检查会员或额度\nS:E\n";
    assert(passport_board_apply(&board, (const uint8_t *)question, strlen(question)));
    assert(passport_board_apply(&board, (const uint8_t *)denied, strlen(denied)));
    assert(board.dialogue_status == PASSPORT_DIALOGUE_ERROR);
    assert(strcmp(board.dialogue_answer, "请检查会员或额度") == 0);
    assert(passport_board_apply(&board, (const uint8_t *)"S:T\n", 4));
    assert(!passport_dialogue_expire(&board, 29999, false));
    assert(passport_dialogue_expire(&board, 30000, false));
    assert(board.dialogue_status == PASSPORT_DIALOGUE_ERROR);
    assert(passport_board_apply(&board, (const uint8_t *)question, strlen(question)));
    assert(passport_board_apply(&board, (const uint8_t *)"P:80\n", 5));
    assert(!passport_dialogue_expire(&board, 59999, false));
    assert(passport_dialogue_expire(&board, 60000, false));
    assert(!passport_dialogue_expire(&board, 61000, false));
    assert(strcmp(board.dialogue_user, "第二个问题") == 0);
    // Late text is usable even if S:A was lost. Idle links keep their answers.
    assert(passport_board_apply(&board, (const uint8_t *)answer, strlen(answer)));
    assert(board.dialogue_status == PASSPORT_DIALOGUE_ANSWERED);
    assert(!passport_dialogue_expire(&board, UINT32_MAX, true));
    assert(strcmp(board.dialogue_answer, "这是回复") == 0);
    assert(passport_board_apply(&board, (const uint8_t *)question, strlen(question)));
    assert(board.dialogue_answer[0] == '\0');
    assert(passport_dialogue_expire(&board, 1, true));
    assert(board.dialogue_status == PASSPORT_DIALOGUE_ERROR);
    assert(board.progress == 80);
}

static void test_passport_dashboard(void)
{
    unsigned scope = 0;
    assert((scope = passport_next_goal(scope)) == 2);
    assert((scope = passport_next_goal(scope)) == 1);
    assert(passport_next_goal(scope) == 0);
    passport_insight_t card = {0};
    passport_insight_next(&card);
    assert(!card.count && !card.index && !card.synced);
    const char first[] = "I:第一条\n";
    const char next[] = "i:下一页\n";
    assert(!passport_insight_apply(&card, (const uint8_t *)next, strlen(next)));
    assert(passport_insight_apply(&card, (const uint8_t *)first, strlen(first)));
    passport_insight_next(&card);
    assert(card.synced && card.count == 1 && card.index == 0);
    assert(passport_insight_apply(&card, (const uint8_t *)next, strlen(next)));
    passport_insight_next(&card);
    assert(card.index == 1 && strcmp(card.pages[card.index], "下一页") == 0);
    assert(passport_next_goal(0) == 2 && card.index == 1);
    passport_insight_next(&card);
    assert(!card.index && strcmp(card.pages[card.index], "第一条") == 0);
    uint8_t too_long[PASSPORT_INSIGHT_PAGE_BYTES + 4];
    memset(too_long, 'a', sizeof(too_long));
    too_long[0] = 'I'; too_long[1] = ':'; too_long[sizeof(too_long) - 1] = '\n';
    assert(!passport_insight_apply(&card, too_long, sizeof(too_long)));
    assert(card.count == 2);
    for (unsigned i = 2; i < PASSPORT_INSIGHT_PAGE_COUNT; i++)
        assert(passport_insight_apply(&card, (const uint8_t *)next, strlen(next)));
    assert(!passport_insight_apply(&card, (const uint8_t *)next, strlen(next)));
    assert(passport_insight_apply(&card, (const uint8_t *)"I:\n", 3));
    assert(!card.count && !card.index && card.synced);
}

int main(void)
{
    test_passport_dashboard();
    test_dialogue_recovery();
    passport_board_t board = { 0 };
    const char full[] =
        "P:42\nY:Build a durable product\nM:Ship the companion\nW:Finish this week's prototype\n"
        "C:3\n0:OShip the BLE bridge\n1:BVerify ASR\n2:DDefine the protocol\nL:en\n";
    assert(passport_board_apply(&board, (const uint8_t *)full, strlen(full)));
    assert(board.language == PASSPORT_LANGUAGE_EN);
    assert(board.progress == 42);
    assert(strcmp(board.year_goal, "Build a durable product") == 0);
    assert(strcmp(board.month_goal, "Ship the companion") == 0);
    assert(strcmp(board.week_goal, "Finish this week's prototype") == 0);
    assert(board.task_count == 3);
    assert(board.tasks[0].status == PASSPORT_TASK_TODO);
    assert(strcmp(board.tasks[0].text, "Ship the BLE bridge") == 0);
    assert(board.tasks[1].status == PASSPORT_TASK_BLOCKED);
    assert(board.tasks[2].status == PASSPORT_TASK_DONE);

    const char *languages[] = { "zh-Hans", "zh-Hant", "en", "es", "fr", "de", "ko", "ja" };
    for (size_t i = 0; i < sizeof(languages) / sizeof(languages[0]); i++) {
        char payload[16];
        int length = snprintf(payload, sizeof(payload), "L:%s\n", languages[i]);
        assert(length > 0);
        assert(passport_board_apply(&board, (const uint8_t *)payload, (size_t)length));
        assert(board.language == (passport_language_t)i);
    }

    passport_board_t before_invalid_language = board;
    const char invalid_language[] = "L:unknown\n";
    assert(!passport_board_apply(
        &board,
        (const uint8_t *)invalid_language,
        strlen(invalid_language)
    ));
    assert(memcmp(&board, &before_invalid_language, sizeof(board)) == 0);

    const char dialogue[] =
        "U:星火\nQ:我接下来应该先做什么？\nS:H\n"
        "A:先完成蓝牙联动，再做真机回归。\nS:A\n";
    assert(passport_board_apply(&board, (const uint8_t *)dialogue, strlen(dialogue)));
    assert(strcmp(board.user_name, "星火") == 0);
    assert(strcmp(board.dialogue_user, "我接下来应该先做什么？") == 0);
    assert(strcmp(board.dialogue_answer, "先完成蓝牙联动，再做真机回归。") == 0);
    assert(board.dialogue_status == PASSPORT_DIALOGUE_ANSWERED);

    const char utf8[] = "P:88\nY:建立长期系统\nM:完成硬件联动\nW:跑通真机语音\n0:O完成蓝牙联动\n";
    assert(passport_board_apply(&board, (const uint8_t *)utf8, strlen(utf8)));
    assert(board.progress == 88);
    assert(strcmp(board.year_goal, "建立长期系统") == 0);
    assert(strcmp(board.month_goal, "完成硬件联动") == 0);
    assert(strcmp(board.week_goal, "跑通真机语音") == 0);
    assert(strcmp(board.tasks[0].text, "完成蓝牙联动") == 0);

    passport_board_t before = board;
    const char invalid[] = "P:101\n";
    assert(!passport_board_apply(&board, (const uint8_t *)invalid, strlen(invalid)));
    assert(memcmp(&board, &before, sizeof(board)) == 0);

    const char invalid_dialogue_status[] = "S:X\n";
    assert(!passport_board_apply(
        &board,
        (const uint8_t *)invalid_dialogue_status,
        strlen(invalid_dialogue_status)
    ));
    assert(memcmp(&board, &before, sizeof(board)) == 0);

    const char partial[] = "C:1\n0:D下一步\n";
    assert(passport_board_apply(&board, (const uint8_t *)partial, strlen(partial)));
    assert(board.progress == 88);
    assert(board.task_count == 1);
    assert(board.tasks[0].status == PASSPORT_TASK_DONE);
    assert(strcmp(board.tasks[0].text, "下一步") == 0);
    assert(strcmp(board.week_goal, "跑通真机语音") == 0);

    const char legacy[] = "N:旧版当前任务\nG:旧版周目标\n";
    assert(passport_board_apply(&board, (const uint8_t *)legacy, strlen(legacy)));
    assert(strcmp(board.tasks[0].text, "旧版当前任务") == 0);
    assert(strcmp(board.week_goal, "旧版周目标") == 0);

    // The host label and theme color are additive lines from newer apps.
    assert(board.theme_color_state == PASSPORT_THEME_COLOR_UNSET);
    const char host[] = "D:Mac\nK:3cff6b\n";
    assert(passport_board_apply(&board, (const uint8_t *)host, strlen(host)));
    assert(strcmp(board.host_name, "Mac") == 0);
    assert(board.theme_color_state == PASSPORT_THEME_COLOR_CUSTOM);
    assert(board.theme_color == 0x3CFF6B);

    const char clear_color[] = "K:\n";
    assert(passport_board_apply(&board, (const uint8_t *)clear_color, strlen(clear_color)));
    assert(board.theme_color_state == PASSPORT_THEME_COLOR_NONE);

    passport_board_t before_bad_color = board;
    const char bad_color[] = "K:12345G\n";
    assert(!passport_board_apply(&board, (const uint8_t *)bad_color, strlen(bad_color)));
    const char short_color[] = "K:FFF\n";
    assert(!passport_board_apply(&board, (const uint8_t *)short_color, strlen(short_color)));
    const char long_host[] = "D:A host label that is far too long\n";
    assert(!passport_board_apply(&board, (const uint8_t *)long_host, strlen(long_host)));
    assert(memcmp(&board, &before_bad_color, sizeof(board)) == 0);
    return 0;
}
