#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "bsp/esp-bsp.h"

#include "demos/lv_demos.h"

void app_main(void)
{
    if (bsp_display_start() == NULL) {
        ESP_LOGE("LVGL", "Display or touch initialization failed");
        return;
    }
    bsp_display_backlight_on();

    bsp_display_lock(-1);
    lv_demo_widgets();
    bsp_display_unlock();


}
