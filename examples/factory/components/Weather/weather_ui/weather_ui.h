#pragma once

#include "esp_log.h"
#include "bsp/esp-bsp.h"

#ifdef __cplusplus
extern "C" {
#endif

void weather_drv_init(void);
void lv_weather_ui_init(void);
void lv_weather_ui_pause(void);
void lv_weather_ui_resume(void);
void lv_weather_ui_deinit(void);
#ifdef __cplusplus
}
#endif
