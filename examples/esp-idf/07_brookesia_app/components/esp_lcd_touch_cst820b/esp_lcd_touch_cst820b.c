/*
 * SPDX-FileCopyrightText: 2015-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 *
 * ESP-IDF transport adapted from the local Espressif esp_lcd_touch driver.
 * CST820B runtime protocol follows the user's RP2350-Touch-AMOLED-1.64/V2/V2
 * lib/Touch/CST820B.c and CST820B.h reference.
 */

#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_lcd_touch_cst820b.h"

#define CST820B_REPORT_START_REG   (0x00)
#define CST820B_REPORT_SIZE        (7)
#define CST820B_CHIP_ID_REG        (0xA7)
#define CST820B_FW_VERSION_REG     (0xA9)
#define CST820B_READ_MODE_REG      (0xFA)
#define CST820B_DIS_AUTOSLEEP_REG  (0xFE)
#define CST820B_POINT_MODE         (0x60)
#define CST820B_EXPECTED_CHIP_ID   (0xB7)
#define CST820B_I2C_TIMEOUT_MS     (100)
#define CST820B_I2C_RETRIES        (4)

static const char *TAG = "CST82xx";

typedef struct {
    esp_lcd_touch_t base;
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t device;
    bool int_gpio_configured;
    bool rst_gpio_configured;
} cst820b_driver_t;

static esp_err_t cst820b_read_data(esp_lcd_touch_handle_t tp);
static bool cst820b_get_xy(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y,
                          uint16_t *strength, uint8_t *point_num, uint8_t max_point_num);
static esp_err_t cst820b_del(esp_lcd_touch_handle_t tp);

/* One register address byte; writes send one value byte, reads use repeated START. */
static esp_err_t cst820b_transfer(cst820b_driver_t *driver, uint8_t reg,
                                 uint8_t *data, size_t len, bool write)
{
    esp_err_t ret = ESP_FAIL;
    for (int attempt = 0; attempt < CST820B_I2C_RETRIES; ++attempt) {
        if (write) {
            const uint8_t command[] = {reg, data[0]};
            ret = i2c_master_transmit(driver->device, command, sizeof(command), CST820B_I2C_TIMEOUT_MS);
        } else {
            ret = i2c_master_transmit_receive(driver->device, &reg, sizeof(reg),
                                              data, len, CST820B_I2C_TIMEOUT_MS);
        }
        if (ret == ESP_OK) {
            return ESP_OK;
        }
        /* ESP_ERR_TIMEOUT also means another device owns the bus mutex.
         * i2c_master_bus_reset() does not take that mutex in IDF 5.5.4:
         * calling it here can abort an ES8311/ES7210/GC0308 transaction.
         * The IDF transaction path recovers hardware errors under its lock.
         * Retry without resetting this shared bus from the touch reader. */
        if (attempt + 1 < CST820B_I2C_RETRIES) {
            vTaskDelay(pdMS_TO_TICKS(2) + 1);
        }
    }
    return ret;
}

static esp_err_t cst820b_configure_point_mode(cst820b_driver_t *driver)
{
    uint8_t value = 0x01;
    esp_err_t ret = cst820b_transfer(driver, CST820B_DIS_AUTOSLEEP_REG, &value, 1, true);
    if (ret != ESP_OK) {
        return ret;
    }
    value = CST820B_POINT_MODE;
    ret = cst820b_transfer(driver, CST820B_READ_MODE_REG, &value, 1, true);
    if (ret != ESP_OK) {
        return ret;
    }
    vTaskDelay(pdMS_TO_TICKS(10));

    uint8_t auto_sleep = 0;
    uint8_t read_mode = 0;
    if (cst820b_transfer(driver, CST820B_DIS_AUTOSLEEP_REG, &auto_sleep, 1, false) == ESP_OK &&
        cst820b_transfer(driver, CST820B_READ_MODE_REG, &read_mode, 1, false) == ESP_OK) {
        ESP_LOGI(TAG, "Config readback: FE=0x%02x, FA=0x%02x (requested FE=0x01, FA=0x60)",
                 (unsigned int)auto_sleep, (unsigned int)read_mode);
        if (auto_sleep != 0x01 || read_mode != CST820B_POINT_MODE) {
            ESP_LOGW(TAG, "Controller configuration differs from the requested coordinate mode");
        }
    } else {
        ESP_LOGW(TAG, "Controller configuration readback failed");
    }
    return ESP_OK;
}

esp_err_t esp_lcd_touch_new_i2c_cst820b(i2c_master_bus_handle_t bus,
                                     const esp_lcd_touch_config_t *config,
                                     esp_lcd_touch_handle_t *tp)
{
    ESP_RETURN_ON_FALSE(tp != NULL, ESP_ERR_INVALID_ARG, TAG, "Touch output handle is NULL");
    *tp = NULL;
    ESP_RETURN_ON_FALSE(bus != NULL && config != NULL, ESP_ERR_INVALID_ARG, TAG, "Invalid bus or touch config");

    cst820b_driver_t *driver = calloc(1, sizeof(*driver));
    ESP_RETURN_ON_FALSE(driver != NULL, ESP_ERR_NO_MEM, TAG, "Touch allocation failed");
    esp_lcd_touch_handle_t touch = &driver->base;
    driver->bus = bus;
    touch->config = *config;
    /* Register only after GPIO/controller initialization succeeds. */
    touch->config.interrupt_callback = NULL;
    touch->data.lock = (portMUX_TYPE)portMUX_INITIALIZER_UNLOCKED;
    touch->read_data = cst820b_read_data;
    touch->get_xy = cst820b_get_xy;
    touch->del = cst820b_del;

    esp_err_t ret = ESP_OK;
    const i2c_device_config_t i2c_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ESP_LCD_TOUCH_IO_I2C_CST820B_ADDRESS,
        .scl_speed_hz = 100000,
    };
    ESP_GOTO_ON_ERROR(i2c_master_bus_add_device(bus, &i2c_config, &driver->device),
                      err, TAG, "Add CST820B I2C device failed");

    if (config->int_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t int_config = {
            .pin_bit_mask = BIT64(config->int_gpio_num),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = config->levels.interrupt ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE,
            .intr_type = config->levels.interrupt ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE,
        };
        ESP_GOTO_ON_ERROR(gpio_config(&int_config), err, TAG, "Configure touch interrupt failed");
        driver->int_gpio_configured = true;
    }
    if (config->rst_gpio_num != GPIO_NUM_NC) {
        const gpio_config_t rst_config = {
            .pin_bit_mask = BIT64(config->rst_gpio_num),
            .mode = GPIO_MODE_OUTPUT,
        };
        ESP_GOTO_ON_ERROR(gpio_config(&rst_config), err, TAG, "Configure touch reset failed");
        driver->rst_gpio_configured = true;
        ESP_GOTO_ON_ERROR(gpio_set_level(config->rst_gpio_num, config->levels.reset),
                          err, TAG, "Assert touch reset failed");
        vTaskDelay(pdMS_TO_TICKS(20));
        ESP_GOTO_ON_ERROR(gpio_set_level(config->rst_gpio_num, !config->levels.reset),
                          err, TAG, "Release touch reset failed");
        vTaskDelay(pdMS_TO_TICKS(210));
    }
    /* With no dedicated reset GPIO, the board's CH32V003 handles reset.
     * The RP2350 reference waits another 50 ms before normal-mode accesses. */
    vTaskDelay(pdMS_TO_TICKS(50));

    uint8_t chip_id = 0;
    const bool id_read = cst820b_transfer(driver, CST820B_CHIP_ID_REG, &chip_id, 1, false) == ESP_OK;
    if (id_read) {
        ESP_LOGI(TAG, "IC id: 0x%02x (CST820B reference 0x%02x)",
                 (unsigned int)chip_id, (unsigned int)CST820B_EXPECTED_CHIP_ID);
    } else {
        ESP_LOGW(TAG, "Chip ID unavailable; trying controller configuration");
    }
    uint8_t firmware_version = 0;
    if (cst820b_transfer(driver, CST820B_FW_VERSION_REG, &firmware_version, 1, false) == ESP_OK) {
        ESP_LOGI(TAG, "Firmware version: 0x%02x (RP2350 update image version: 0x02)",
                 (unsigned int)firmware_version);
    } else {
        ESP_LOGW(TAG, "Firmware version unavailable; trying controller configuration");
    }

    const esp_err_t mode_ret = cst820b_configure_point_mode(driver);
    if (id_read && chip_id == CST820B_EXPECTED_CHIP_ID) {
        ESP_GOTO_ON_ERROR(mode_ret, err, TAG, "Configure CST820B point mode failed");
    } else {
        /* The address alone cannot identify the CST variant. Check its actual
         * report before accepting a panel with a different or unreadable ID. */
        ESP_GOTO_ON_ERROR(cst820b_read_data(touch), err, TAG, "Invalid CST point report at 0x15");
        touch->data.points = 0;
        if (mode_ret != ESP_OK) {
            ESP_LOGW(TAG, "CST820B mode setup returned %s; using the panel's point report", esp_err_to_name(mode_ret));
        }
    }
    if (config->interrupt_callback != NULL) {
        ESP_GOTO_ON_ERROR(esp_lcd_touch_register_interrupt_callback(touch, config->interrupt_callback),
                          err, TAG, "Register touch interrupt failed");
    }

    *tp = touch;
    ESP_LOGI(TAG, "Initialized: I2C 0x15, 100 kHz, report 0x00-0x06");
    return ESP_OK;

err:
    cst820b_del(touch);
    return ret;
}

static esp_err_t cst820b_read_data(esp_lcd_touch_handle_t tp)
{
    ESP_RETURN_ON_FALSE(tp != NULL, ESP_ERR_INVALID_ARG, TAG, "Touch handle is NULL");
    /* Match CST820B_Get_Point(): read the complete 0x00..0x06 report.
     * Byte 1 is GestureID, byte 2 is FingerNum, bytes 3..6 hold 12-bit XY.
     * The reference does not interpret XposH's upper bits as release events. */
    uint8_t frame[CST820B_REPORT_SIZE] = {0};
    esp_err_t ret = cst820b_transfer((cst820b_driver_t *)tp, CST820B_REPORT_START_REG,
                                    frame, sizeof(frame), false);
    uint8_t points = 0;
    uint16_t x = 0;
    uint16_t y = 0;
    if (ret == ESP_OK) {
        if (frame[2] > 1) {
            /* Includes all-0xff frames. Do not mask an invalid count into 1. */
            ret = ESP_ERR_INVALID_RESPONSE;
        } else if (frame[2] == 1) {
            x = ((uint16_t)(frame[3] & 0x0f) << 8) | frame[4];
            y = ((uint16_t)(frame[5] & 0x0f) << 8) | frame[6];
            /* The reference accepts the exact panel width/height as edge
             * samples, clamps them by one pixel, and rejects larger values.
             * Rejecting corrupt coordinates avoids phantom edge presses. */
            if ((uint32_t)x > (uint32_t)tp->config.x_max + 1U ||
                (uint32_t)y > (uint32_t)tp->config.y_max + 1U) {
                ret = ESP_ERR_INVALID_RESPONSE;
            } else {
                if (x > tp->config.x_max) x = tp->config.x_max;
                if (y > tp->config.y_max) y = tp->config.y_max;
                points = 1;
            }
        }
    }

    portENTER_CRITICAL(&tp->data.lock);
    tp->data.points = points;
    if (points == 1) {
        tp->data.coords[0].x = x;
        tp->data.coords[0].y = y;
        tp->data.coords[0].strength = 0;
    }
    portEXIT_CRITICAL(&tp->data.lock);
    /* The local LVGL adapter releases the interaction on read errors. */
    return ret;
}

static bool cst820b_get_xy(esp_lcd_touch_handle_t tp, uint16_t *x, uint16_t *y,
                          uint16_t *strength, uint8_t *point_num, uint8_t max_point_num)
{
    ESP_RETURN_ON_FALSE(tp != NULL && x != NULL && y != NULL && point_num != NULL && max_point_num > 0,
                        false, TAG, "Invalid coordinate arguments");
    portENTER_CRITICAL(&tp->data.lock);
    *point_num = tp->data.points;
    if (*point_num > 0) {
        x[0] = tp->data.coords[0].x;
        y[0] = tp->data.coords[0].y;
        if (strength != NULL) {
            strength[0] = tp->data.coords[0].strength;
        }
    }
    tp->data.points = 0;
    portEXIT_CRITICAL(&tp->data.lock);
    return *point_num > 0;
}

static esp_err_t cst820b_del(esp_lcd_touch_handle_t tp)
{
    ESP_RETURN_ON_FALSE(tp != NULL, ESP_ERR_INVALID_ARG, TAG, "Touch handle is NULL");
    cst820b_driver_t *driver = (cst820b_driver_t *)tp;
    if (driver->int_gpio_configured) {
        if (tp->config.interrupt_callback != NULL) {
            esp_lcd_touch_register_interrupt_callback(tp, NULL);
        }
        gpio_reset_pin(tp->config.int_gpio_num);
    }
    if (driver->rst_gpio_configured) {
        gpio_reset_pin(tp->config.rst_gpio_num);
    }
    esp_err_t ret = ESP_OK;
    if (driver->device != NULL) {
        ret = i2c_master_bus_rm_device(driver->device);
    }
    free(driver);
    return ret;
}
