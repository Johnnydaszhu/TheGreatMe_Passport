#pragma once

#include <stdint.h>

#define PASSPORT_DIM_AFTER_MS 30000U
#define PASSPORT_DARK_AFTER_MS 90000U
#define PASSPORT_CODEC_IDLE_MS 6000U
#define PASSPORT_SPEAKER_STALL_MS 5000U

// Subtract timestamps as unsigned values so wrapping uptime stays monotonic.
static inline unsigned passport_backlight(uint32_t idle_ms)
{
    if (idle_ms >= PASSPORT_DARK_AFTER_MS) return 0;
    if (idle_ms >= PASSPORT_DIM_AFTER_MS) return 20;
    return 100;
}

#define PASSPORT_VOLUME_DEFAULT 100
#define PASSPORT_VOLUME_STEP 10

// Clamp restored values and key adjustments without wrapping at either end.
static inline unsigned passport_volume_adjust(unsigned percent, int direction)
{
    int volume = (int)(percent > 100U ? 100U : percent);
    if (direction > 0) volume += PASSPORT_VOLUME_STEP;
    if (direction < 0) volume -= PASSPORT_VOLUME_STEP;
    if (volume < 0) return 0;
    return volume > 100 ? 100U : (unsigned)volume;
}
