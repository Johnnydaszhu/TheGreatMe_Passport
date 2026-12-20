#include <assert.h>
#include <stdio.h>

#include "passport_settings.h"

int main(void)
{
    assert(passport_backlight(0) == 100);
    assert(passport_backlight(29999) == 100);
    assert(passport_backlight(30000) == 20);
    assert(passport_backlight(89999) == 20);
    assert(passport_backlight(90000) == 0);
    assert(passport_backlight(UINT32_MAX) == 0);
    assert(passport_backlight(12U - (UINT32_MAX - 30000U)) == 20);
    unsigned volume = PASSPORT_VOLUME_DEFAULT;
    for (unsigned step = 0; step < 10; step++) {
        volume = passport_volume_adjust(volume, -1);
        assert(volume == 90U - step * 10U);
    }
    assert(passport_volume_adjust(volume, -1) == 0);
    for (unsigned step = 0; step < 10; step++) {
        volume = passport_volume_adjust(volume, 1);
        assert(volume == (step + 1) * 10U);
    }
    assert(passport_volume_adjust(volume, 1) == 100);
    assert(passport_volume_adjust(95, 1) == 100);
    assert(passport_volume_adjust(5, -1) == 0);
    assert(passport_volume_adjust(255, 0) == 100);
    assert(passport_volume_adjust(40, 0) == 40);
    puts("passport settings tests passed");
    return 0;
}
