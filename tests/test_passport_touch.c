#include <assert.h>
#include <stdio.h>

#include "bsp_pins.h"
#include "passport_touch.h"

static void check_scale(int size)
{
    assert(bsp_watch_edge(0, size) == 0);
    assert(bsp_watch_edge(BSP_M5_WIDTH, size) == size);
    for (int i = 0; i < size; ++i) {
        int p = bsp_watch_coord(i, size);
        assert(p >= 0 && p < BSP_M5_WIDTH);
        assert(bsp_watch_edge(p, size) <= i && i < bsp_watch_edge(p + 1, size));
    }
}

static void check_buttons(bool round)
{
    int height = round ? BSP_M5_WIDTH : BSP_CORE_HEIGHT;
    for (int i = TOUCH_A; i <= TOUCH_THEME; ++i) {
        passport_key_t key = (passport_key_t)i;
        passport_rect_t b = passport_control(round, key);
        assert(b.w > 0 && b.h > 0);
        assert(b.x >= 0 && b.y >= 0 && b.x + b.w <= BSP_M5_WIDTH && b.y + b.h <= height);
        for (int x = b.x; x < b.x + b.w; ++x) {
            for (int y = b.y; y < b.y + b.h; ++y) {
                if (round) {
                    int dx = x - 160, dy = y - 160;
                    assert(dx * dx + dy * dy <= 152 * 152);
                }
                assert(passport_touch_key(round, true, x, y) == key);
                assert(passport_touch_key(round, false, x, y) ==
                       (key == TOUCH_THEME ? TOUCH_WAKE : key));
            }
        }
    }
    assert(passport_touch_key(round, false, 160, 110) == TOUCH_WAKE);
}

int main(void)
{
    check_scale(BSP_WATCH_VISIBLE);
    check_scale(BSP_WATCH_PADDED);
    check_buttons(false);
    check_buttons(true);

    passport_press_t p = {0};
    assert(passport_press_update(&p, TOUCH_NONE, 0) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_A, 1) == KEY_PRESS);
    assert(passport_press_update(&p, TOUCH_A, 600) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_NONE, 600) == KEY_CLICK);
    assert(passport_press_update(&p, TOUCH_B, 700) == KEY_PRESS);
    assert(passport_press_update(&p, TOUCH_B, 1300) == KEY_HOLD);
    assert(passport_press_update(&p, TOUCH_B, 2400) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_NONE, 2500) == KEY_RELEASE);
    assert(passport_press_update(&p, TOUCH_NONE, 2600) == KEY_IDLE);

    // Hold across uptime wrap, then slide to a different route and back.
    assert(passport_press_update(&p, TOUCH_B, UINT32_MAX - 99) == KEY_PRESS);
    assert(passport_press_update(&p, TOUCH_B, 500) == KEY_HOLD);
    assert(passport_press_update(&p, TOUCH_A, 530) == KEY_RELEASE);
    assert(p.key == TOUCH_WAKE);
    assert(passport_press_update(&p, TOUCH_B, 1200) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_NONE, 1300) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_SETTINGS, 1400) == KEY_PRESS);
    assert(passport_press_update(&p, TOUCH_SETTINGS, 2600) == KEY_IDLE);
    assert(passport_press_update(&p, TOUCH_NONE, 2610) == KEY_CLICK);
    puts("passport touch, circular bounds and display scaling tests passed");
    return 0;
}
