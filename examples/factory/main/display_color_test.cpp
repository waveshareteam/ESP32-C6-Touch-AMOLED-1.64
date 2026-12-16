#include "display_color_test.hpp"

#include <cstdlib>
#include "bsp/esp-bsp.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

namespace {

constexpr uint32_t COLORS[] = {0xFF0000, 0x00FF00, 0x0000FF, 0xFFFF00, 0xFFFFFF};
constexpr uint32_t COLOR_PERIOD_MS = 1500;
constexpr uint32_t DOUBLE_TAP_MS = 600;
constexpr int32_t TAP_MOVE_LIMIT = 35;

struct ColorTest {
    lv_obj_t *screen = nullptr;
    lv_indev_t *touch = nullptr;
    lv_timer_t *timer = nullptr;
    SemaphoreHandle_t done = nullptr;
    size_t color_index = 0;
    int32_t width = 0;
    int32_t height = 0;
    lv_point_t press_point = {};
    lv_point_t last_tap_point = {};
    uint32_t last_tap_tick = 0;
    bool has_first_tap = false;
    bool tap_valid = false;
    bool finished = false;
};

bool points_close(const lv_point_t &a, const lv_point_t &b)
{
    return std::abs(a.x - b.x) <= TAP_MOVE_LIMIT && std::abs(a.y - b.y) <= TAP_MOVE_LIMIT;
}

void next_color(lv_timer_t *timer)
{
    auto *test = static_cast<ColorTest *>(lv_timer_get_user_data(timer));
    test->color_index = (test->color_index + 1) % (sizeof(COLORS) / sizeof(COLORS[0]));
    lv_obj_set_style_bg_color(test->screen, lv_color_hex(COLORS[test->color_index]), 0);
}

void on_touch(lv_event_t *event)
{
    const lv_event_code_t code = lv_event_get_code(event);
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING && code != LV_EVENT_RELEASED && code != LV_EVENT_PRESS_LOST &&
        code != LV_EVENT_LONG_PRESSED && code != LV_EVENT_SHORT_CLICKED) {
        return;
    }
    auto *test = static_cast<ColorTest *>(lv_event_get_user_data(event));
    if (test->finished || lv_event_get_indev(event) != test->touch) {
        return;
    }

    lv_point_t point;
    lv_indev_get_point(test->touch, &point);
    switch (code) {
    case LV_EVENT_PRESSED:
        test->press_point = point;
        test->tap_valid = true;
        ESP_LOGI("color_test", "Touch down: (%ld, %ld)",
                 static_cast<long>(point.x), static_cast<long>(point.y));
        break;
    case LV_EVENT_RELEASED:
        ESP_LOGI("color_test", "Touch up: (%ld, %ld)",
                 static_cast<long>(point.x), static_cast<long>(point.y));
        break;
    case LV_EVENT_PRESSING:
        if (!points_close(point, test->press_point)) {
            test->tap_valid = false;
            test->has_first_tap = false;
        }
        break;
    case LV_EVENT_PRESS_LOST:
    case LV_EVENT_LONG_PRESSED:
        test->tap_valid = false;
        test->has_first_tap = false;
        ESP_LOGI("color_test", "Tap cancelled: long press or touch lost");
        break;
    case LV_EVENT_SHORT_CLICKED: {
        if (!test->tap_valid || !points_close(point, test->press_point)) {
            test->has_first_tap = false;
            ESP_LOGI("color_test", "Tap ignored: long press or dragging");
            break;
        }
        test->tap_valid = false;
        if (test->has_first_tap && lv_tick_elaps(test->last_tap_tick) <= DOUBLE_TAP_MS &&
            points_close(point, test->last_tap_point)) {
            test->finished = true;
            lv_timer_pause(test->timer);
            ESP_LOGI("color_test", "Double tap accepted");
            xSemaphoreGive(test->done);
        } else {
            test->has_first_tap = true;
            test->last_tap_point = point;
            test->last_tap_tick = lv_tick_get();
            ESP_LOGI("color_test", "First tap accepted; tap nearby again within 600 ms");
        }
        break;
    }
    default:
        break;
    }
}

} // namespace

void run_display_color_test(lv_display_t *display, lv_indev_t *touch)
{
    ESP_ERROR_CHECK(display && touch ? ESP_OK : ESP_ERR_INVALID_ARG);
    ColorTest test;
    test.touch = touch;
    test.done = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(test.done ? ESP_OK : ESP_ERR_NO_MEM);

    ESP_ERROR_CHECK(bsp_display_lock(-1));
    lv_display_t *previous_default = lv_display_get_default();
    lv_display_set_default(display);
    lv_obj_t *previous_screen = lv_display_get_screen_active(display);
    test.width = lv_display_get_horizontal_resolution(display);
    test.height = lv_display_get_vertical_resolution(display);
    test.screen = lv_obj_create(nullptr);
    ESP_ERROR_CHECK(test.screen ? ESP_OK : ESP_ERR_NO_MEM);
    lv_obj_remove_style_all(test.screen);
    lv_obj_set_size(test.screen, test.width, test.height);
    lv_obj_set_style_bg_opa(test.screen, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(test.screen, lv_color_hex(COLORS[0]), 0);
    lv_obj_remove_flag(test.screen, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(test.screen, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(test.screen, on_touch, LV_EVENT_ALL, &test);
    test.timer = lv_timer_create(next_color, COLOR_PERIOD_MS, &test);
    ESP_ERROR_CHECK(test.timer ? ESP_OK : ESP_ERR_NO_MEM);
    lv_screen_load(test.screen);
    lv_display_set_default(previous_default);
    bsp_display_unlock();

    ESP_LOGI("color_test", "RGBYW test: 1500 ms each; double tap anywhere within 600 ms to enter the main screen");
    // Never hold the GUI lock while waiting for touch events from the LVGL task.
    xSemaphoreTake(test.done, portMAX_DELAY);

    ESP_ERROR_CHECK(bsp_display_lock(-1));
    lv_timer_delete(test.timer);
    lv_obj_remove_event_cb_with_user_data(test.screen, on_touch, &test);
    lv_screen_load(previous_screen);
    lv_obj_delete(test.screen);
    bsp_display_unlock();
    vSemaphoreDelete(test.done);
    ESP_LOGI("color_test", "Color test finished; starting main screen");
}
