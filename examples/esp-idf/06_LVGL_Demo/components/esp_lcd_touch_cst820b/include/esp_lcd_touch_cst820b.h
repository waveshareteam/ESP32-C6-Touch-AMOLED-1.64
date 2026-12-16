/*
 * SPDX-License-Identifier: Apache-2.0
 */
#pragma once

#include "driver/i2c_master.h"
#include "esp_lcd_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ESP_LCD_TOUCH_IO_I2C_CST820B_ADDRESS (0x15)

/**
 * Create a CST820B/CST821B-compatible touch controller on an initialized bus.
 * The driver owns its I2C device handle; the caller retains ownership of the bus.
 * With rst_gpio_num = GPIO_NUM_NC, board initialization must release reset first.
 * Uses the full 0x00..0x06 single-point report. The CST820B reference ID
 * requires point mode 0x60. Other IDs must produce a valid report.
 * x_max/y_max are inclusive maxima (279/455 for a 280x456 panel).
 */
esp_err_t esp_lcd_touch_new_i2c_cst820b(i2c_master_bus_handle_t bus,
                                     const esp_lcd_touch_config_t *config,
                                     esp_lcd_touch_handle_t *tp);

#ifdef __cplusplus
}
#endif
