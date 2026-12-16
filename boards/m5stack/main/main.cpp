#include <M5Unified.h>
#include "lvgl.h"
#include "bsp_pins.h"
extern "C" {
#include "bsp_audio.h"
#include "bsp_display.h"
#include "demo.h"
}

extern "C" void app_main(void)
{
    if (bsp_display_init() != ESP_OK || bsp_audio_init() != ESP_OK || !bsp_lvgl_init()) {
        ESP_LOGE("passport", "Check the M5Stack board selection, display, touch, audio and PSRAM");
        return;
    }
    const bool round = M5.getBoard() == m5::board_t::board_M5StopWatch;
    // All UI, input and timer handlers run in this one task.
    demo_ble_enter();
    while (true) {
        M5.update();
        int x = -1, y = -1;
        if (M5.Touch.getCount() && M5.Touch.getDetail().isPressed()) {
            const auto &point = M5.Touch.getDetail();
            x = round ? bsp_watch_coord(point.x, M5.Display.width()) : point.x;
            y = round ? bsp_watch_coord(point.y, M5.Display.height()) : point.y;
        }
        demo_ble_touch(round && M5.BtnA.isPressed(), round && M5.BtnB.isPressed(), x, y);
        lv_timer_handler();
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
