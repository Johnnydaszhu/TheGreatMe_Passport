// M5Unified owns the board-specific power sequencing, panel, codec and I2S.
// The application calls display functions from its single LVGL task, and
// serializes all audio calls with the existing codec lock.
#include <M5Unified.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "lvgl.h"
extern "C" {
#include "bsp_pins.h"
#include "bsp_audio.h"
#include "bsp_battery.h"
#include "bsp_display.h"
}

static bool round_face;
static uint16_t *scaled;
static uint32_t sample_rate;

esp_err_t bsp_display_init(void)
{
    auto cfg = M5.config();
    cfg.internal_imu = false;
    cfg.internal_rtc = false;
    cfg.output_power = false;
    M5.begin(cfg);

    round_face = M5.getBoard() == m5::board_t::board_M5StopWatch;
    if (!M5.Touch.isEnabled()) return ESP_ERR_NOT_SUPPORTED;
#ifdef CONFIG_SPIRAM_MODE_OCT
    if (!round_face) return ESP_ERR_NOT_SUPPORTED;
#else
    if (M5.getBoard() != m5::board_t::board_M5StackCoreS3 &&
        M5.getBoard() != m5::board_t::board_M5StackCoreS3SE) return ESP_ERR_NOT_SUPPORTED;
#endif
    const int w = M5.Display.width(), h = M5.Display.height();
    // The 466 px AMOLED may expose a padded, even-aligned 468 px driver surface.
    if (round_face ? (w != h || (w != BSP_WATCH_VISIBLE && w != BSP_WATCH_PADDED)) : (w != BSP_M5_WIDTH || h != BSP_CORE_HEIGHT)) {
        return ESP_ERR_INVALID_SIZE;
    }
    M5.Display.setSwapBytes(true); // LVGL provides native little-endian RGB565.
    if (round_face) M5.Display.setAutoDisplay(false);
    return ESP_OK;
}

int bsp_battery_soc(void)
{
    return M5.Power.getBatteryLevel();
}

void bsp_display_backlight(uint8_t percent)
{
    M5.Display.setBrightness(percent * 255 / 100);
}

static void flush(lv_display_t *display, const lv_area_t *area, uint8_t *data)
{
    const auto *pixels = reinterpret_cast<const uint16_t *>(data);
    int width = lv_area_get_width(area);
    if (!round_face) {
        M5.Display.pushImage(area->x1, area->y1, width, lv_area_get_height(area), pixels);
    } else {
        // Map absolute edges so partial cursor and waveform refreshes meet
        // exactly. Use the same inverse transform for the touch coordinates.
        const int size = M5.Display.width();
        int x0 = bsp_watch_edge(area->x1, size), x1 = bsp_watch_edge(area->x2 + 1, size);
        int y1 = bsp_watch_edge(area->y2 + 1, size);
        for (int y = bsp_watch_edge(area->y1, size); y < y1; y += 16) {
            int lines = std::min(16, y1 - y);
            uint16_t *dst = scaled;
            for (int row = y; row < y + lines; ++row) {
                const uint16_t *src = pixels + (bsp_watch_coord(row, size) - area->y1) * width;
                for (int x = x0; x < x1; ++x) *dst++ = src[bsp_watch_coord(x, size) - area->x1];
            }
            M5.Display.pushImage(x0, y, x1 - x0, lines, scaled);
        }
        if (lv_display_flush_is_last(display)) M5.Display.display();
    }
    lv_display_flush_ready(display);
}

lv_display_t *bsp_lvgl_init(void)
{
    constexpr size_t bytes = BSP_M5_WIDTH * 16 * sizeof(uint16_t);
    auto *buf = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return nullptr;
    if (round_face) {
        scaled = static_cast<uint16_t *>(heap_caps_malloc(M5.Display.width() * 16 * sizeof(uint16_t),
                                                        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!scaled) { free(buf); return nullptr; }
    }
    lv_init();
    lv_tick_set_cb([]() { return static_cast<uint32_t>(esp_timer_get_time() / 1000); });
    auto *display = lv_display_create(BSP_M5_WIDTH, round_face ? BSP_M5_WIDTH : BSP_CORE_HEIGHT);
    if (!display) { free(scaled); free(buf); return nullptr; }
    lv_display_set_buffers(display, buf, nullptr, bytes, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, flush);
    return display;
}

esp_err_t bsp_audio_init(void)
{
    return M5.Mic.isEnabled() && M5.Speaker.isEnabled() ? ESP_OK : ESP_ERR_NOT_SUPPORTED;
}

esp_err_t bsp_audio_set_format(uint32_t hz, uint8_t bits, uint8_t ch)
{
    if ((hz != 8000 && hz != 16000) || bits != 16 || ch != 1) return ESP_ERR_NOT_SUPPORTED;
    sample_rate = hz;
    return ESP_OK;
}

void bsp_audio_set_volume(uint8_t percent)
{
    M5.Speaker.setVolume(percent * 255 / 100);
}

void bsp_audio_standby(void)
{
    if (M5.Mic.isRunning()) M5.Mic.end();
    if (M5.Speaker.isRunning()) M5.Speaker.end();
}

esp_err_t bsp_audio_write(const void *pcm, size_t bytes)
{
    // playRaw queues pointers. Never hand it the decoder's reusable buffer.
    static int16_t blocks[2][1600];
    static unsigned next;
    if (!pcm || !bytes || bytes % 2 || bytes > sizeof(blocks[0]) || !sample_rate) {
        return ESP_ERR_INVALID_ARG;
    }
    if (M5.Mic.isRunning()) M5.Mic.end();
    int64_t deadline = esp_timer_get_time() + 500000;
    while (M5.Speaker.isPlaying(0) >= 2) {
        if (esp_timer_get_time() >= deadline) { M5.Speaker.end(); return ESP_ERR_TIMEOUT; }
        vTaskDelay(1);
    }
    memcpy(blocks[next], pcm, bytes);
    if (!M5.Speaker.playRaw(blocks[next], bytes / 2, sample_rate, false, 1, 0)) return ESP_FAIL;
    next ^= 1;
    return ESP_OK;
}

esp_err_t bsp_audio_read(void *pcm, size_t bytes)
{
    if (!pcm || !bytes || bytes % 2 || sample_rate != 16000) return ESP_ERR_INVALID_ARG;
    // Finish the cue before changing direction on the shared I2S pins.
    int64_t deadline = esp_timer_get_time() + 500000;
    if (M5.Speaker.isRunning()) {
        while (M5.Speaker.isPlaying(0)) {
            if (esp_timer_get_time() >= deadline) { M5.Speaker.end(); return ESP_ERR_TIMEOUT; }
            vTaskDelay(1);
        }
        M5.Speaker.end();
    }
    if (!M5.Mic.record(static_cast<int16_t *>(pcm), bytes / 2, sample_rate)) return ESP_FAIL;
    deadline = esp_timer_get_time() + 500000;
    while (M5.Mic.isRecording()) {
        if (esp_timer_get_time() >= deadline) { M5.Mic.end(); return ESP_ERR_TIMEOUT; }
        vTaskDelay(1);
    }
    return ESP_OK;
}
