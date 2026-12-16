/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "systems/phone/esp_brookesia_phone_app.hpp"
#include "lvgl.h"
#include "bsp/esp-bsp.h"
#include "wifi_service_drv/wifi_service_drv.h"

namespace esp_brookesia::apps
{

    /**
     * @brief Settings application for displaying a list of options
     *
     */
    class Settings : public systems::phone::App
    {
    public:
        static Settings *requestInstance(bool use_status_bar = true, bool use_navigation_bar = false);
        ~Settings();
        bool run(void) override;
        void register_wifi_evt_callback(wifi_evt_callback_func_t callback);
    protected:
        Settings(bool use_status_bar, bool use_navigation_bar);

        // bool run(void) override;
        bool back(void) override;
        bool close(void) override;
        bool init(void) override;
        bool deinit(void) override;
        bool pause(void) override;
        bool resume(void) override;
        
    private:
        static Settings *_instance;
    };

} // namespace esp_brookesia::apps