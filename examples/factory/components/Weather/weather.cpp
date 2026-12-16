/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "weather.hpp"
#include "lvgl.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Weather"
#include "esp_lib_utils.h"
#include "sdkconfig.h"
#include "bsp/esp-bsp.h"
#include "weather_ui/weather_ui.h"
 
LV_IMG_DECLARE(img_app_weather);

#define APP_NAME "Weather"

namespace esp_brookesia::apps
{

    Weather *Weather::_instance = nullptr;

    Weather *Weather::requestInstance(bool use_status_bar, bool use_navigation_bar)
    {
        if (_instance == nullptr)
        {
            _instance = new Weather(use_status_bar, use_navigation_bar);
        }
        return _instance;
    }

    Weather::Weather(bool use_status_bar, bool use_navigation_bar) : App(APP_NAME, &img_app_weather, true, use_status_bar, use_navigation_bar)                                   
    {
    }

    Weather::~Weather()
    {

    }

    bool Weather::run(void)
    {
        ESP_UTILS_LOGD("Run");

        lv_weather_ui_init();
        return true;
    }

    bool Weather::back(void)
    {
        ESP_UTILS_LOGD("Back");
        // If the app needs to exit, call notifyCoreClosed() to notify the core to close the app
        ESP_UTILS_CHECK_FALSE_RETURN(notifyCoreClosed(), false, "Notify core closed failed");
        return true;
    }

    bool Weather::close(void)
    {
        ESP_UTILS_LOGD("Close");
        lv_weather_ui_deinit();
        return true;
    }

    bool Weather::init()
    {
        ESP_UTILS_LOGD("Init");
        weather_drv_init();
        return true;
    }

    bool Weather::deinit()
    {
        ESP_UTILS_LOGD("Deinit");
        return true;
    }

    bool Weather::pause()
    {
        ESP_UTILS_LOGD("Pause");
        lv_weather_ui_pause();
        return true;
    }

    bool Weather::resume()
    {
        ESP_UTILS_LOGD("Resume");
        lv_weather_ui_resume();
        return true;
    }

} // namespace esp_brookesia::apps