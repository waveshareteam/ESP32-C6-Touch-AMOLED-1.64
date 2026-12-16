/*
 * SPDX-FileCopyrightText: 2023-2025 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <algorithm>
#include <cstdlib>
#include "lvgl.h"
#include "esp_brookesia.hpp"
#ifdef ESP_UTILS_LOG_TAG
#   undef ESP_UTILS_LOG_TAG
#endif
#define ESP_UTILS_LOG_TAG "BS:Drawpanel"
#include "esp_lib_utils.h"
#include "Drawpanel.hpp"

#define APP_NAME "DrawPanel"
LV_IMG_DECLARE(img_app_drawpanel);

namespace esp_brookesia::apps {

static constexpr int DRAW_STROKE_WIDTH = 10;

static void configureFixedDrawObject(lv_obj_t *obj, bool clickable)
{
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_SCROLL_ELASTIC |
                      LV_OBJ_FLAG_SCROLL_MOMENTUM | LV_OBJ_FLAG_SCROLL_CHAIN |
                      LV_OBJ_FLAG_GESTURE_BUBBLE | LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_scrollbar_mode(obj, LV_SCROLLBAR_MODE_OFF);
    if (clickable) {
        lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    } else {
        lv_obj_remove_flag(obj, LV_OBJ_FLAG_CLICKABLE | LV_OBJ_FLAG_PRESS_LOCK);
    }
}

static systems::phone::App::Config drawingConfig(bool status_bar, bool navigation_bar)
{
    auto config = systems::phone::App::Config::SIMPLE_CONSTRUCTOR(nullptr, status_bar, navigation_bar);
    // Edge strokes must not invoke the phone's global navigation gestures.
    // A floating corner button provides an explicit back action instead.
    config.flags.enable_navigation_gesture = false;
    return config;
}

Drawpanel *Drawpanel::_instance = nullptr;

Drawpanel *Drawpanel::requestInstance(bool use_status_bar, bool use_navigation_bar)
{
    if (_instance == nullptr) {
        _instance = new Drawpanel(use_status_bar, use_navigation_bar);
    }
    return _instance;
}

Drawpanel::Drawpanel(bool use_status_bar, bool use_navigation_bar) :
    App(systems::base::App::Config::SIMPLE_CONSTRUCTOR(APP_NAME, &img_app_drawpanel, true),
        drawingConfig(use_status_bar, use_navigation_bar)),
    _panel_obj(nullptr)
{
}

Drawpanel::~Drawpanel()
{
    close();
}

bool Drawpanel::run()
{
    close();
    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_pad_all(screen, 0, 0);
    lv_obj_set_style_bg_color(screen, lv_color_white(), 0);
    configureFixedDrawObject(screen, true);

    _root_obj = lv_obj_create(screen);
    ESP_UTILS_CHECK_NULL_RETURN(_root_obj, false, "Create drawing root failed");
    lv_obj_remove_style_all(_root_obj);
    lv_obj_set_size(_root_obj, lv_pct(100), lv_pct(100));
    lv_obj_set_pos(_root_obj, 0, 0);
    configureFixedDrawObject(_root_obj, true);
    lv_obj_add_event_cb(_root_obj, root_delete_event_cb, LV_EVENT_DELETE, this);
    lv_obj_update_layout(_root_obj);
    const int32_t width = lv_obj_get_width(_root_obj);
    const int32_t height = lv_obj_get_height(_root_obj);
    if (width <= 0 || height <= 0) {
        close();
        ESP_UTILS_LOGE("Invalid drawing area");
        return false;
    }

    // White and red need only two palette entries. The C6 has no PSRAM:
    // ~16 KB for 280x456 versus ~250 KB for an RGB565 buffer of that size.
    // Keep LV_BIN_DECODER_RAM_LOAD disabled so display decoding is per line.
    _draw_buffer = lv_draw_buf_create(width, height, LV_COLOR_FORMAT_I1, LV_STRIDE_AUTO);
    if (!_draw_buffer) {
        close();
        ESP_UTILS_LOGE("Allocate drawing bitmap failed");
        return false;
    }
    _panel_obj = lv_canvas_create(_root_obj);
    if (!_panel_obj) {
        close();
        ESP_UTILS_LOGE("Create drawing canvas failed");
        return false;
    }
    lv_obj_remove_style_all(_panel_obj);
    lv_canvas_set_draw_buf(_panel_obj, _draw_buffer);
    lv_obj_set_pos(_panel_obj, 0, 0);
    configureFixedDrawObject(_panel_obj, true);
    lv_canvas_set_palette(_panel_obj, 0, lv_color_to_32(lv_color_white(), LV_OPA_COVER));
    lv_canvas_set_palette(_panel_obj, 1, lv_color_to_32(lv_color_hex(0xFF0000), LV_OPA_COVER));
    clearCanvas();
    for (const auto code : {LV_EVENT_PRESSED, LV_EVENT_PRESSING, LV_EVENT_RELEASED, LV_EVENT_PRESS_LOST}) {
        lv_obj_add_event_cb(_panel_obj, touch_event_cb, code, this);
    }

    // Create controls after the canvas so only their own bounds cover it.
    lv_obj_t *back_button = lv_button_create(_root_obj);
    lv_obj_set_size(back_button, 40, 32);
    lv_obj_align(back_button, LV_ALIGN_TOP_LEFT, 12, 12);
    configureFixedDrawObject(back_button, true);
    lv_obj_add_event_cb(back_button, back_event_cb, LV_EVENT_CLICKED, this);
    lv_obj_t *back_label = lv_label_create(back_button);
    lv_label_set_text(back_label, LV_SYMBOL_LEFT);
    lv_obj_center(back_label);

    lv_obj_t *clear_button = lv_button_create(_root_obj);
    lv_obj_set_size(clear_button, 60, 32);
    lv_obj_align(clear_button, LV_ALIGN_TOP_RIGHT, -12, 12);
    configureFixedDrawObject(clear_button, true);
    lv_obj_add_event_cb(clear_button, clear_event_cb, LV_EVENT_CLICKED, this);
    lv_obj_t *clear_label = lv_label_create(clear_button);
    lv_label_set_text(clear_label, "Clear");
    lv_obj_center(clear_label);

    ESP_UTILS_LOGI("Drawing area: %ld x %ld, bitmap stride: %u bytes", (long)width, (long)height,
                   (unsigned)_draw_buffer->header.stride);
    return true;
}

bool Drawpanel::back()
{
    return notifyCoreClosed();
}

bool Drawpanel::close()
{
    if (_root_obj) {
        lv_obj_remove_event_cb_with_user_data(_root_obj, root_delete_event_cb, this);
        lv_obj_delete(_root_obj);
        _root_obj = nullptr;
    }
    _panel_obj = nullptr;
    // The canvas must be deleted before its backing storage is released.
    if (_draw_buffer) {
        lv_image_cache_drop(_draw_buffer);
        lv_draw_buf_destroy(_draw_buffer);
        _draw_buffer = nullptr;
    }
    _has_prev_point = false;
    return true;
}

bool Drawpanel::init() { return true; }
bool Drawpanel::deinit() { return close(); }
bool Drawpanel::pause() { _has_prev_point = false; return true; }
bool Drawpanel::resume() { _has_prev_point = false; return true; }

void Drawpanel::clearCanvas()
{
    _has_prev_point = false;
    if (!_panel_obj || !_draw_buffer) return;
    // Clear pixel bits only; lv_draw_buf_clear preserves the I1 palette.
    lv_draw_buf_clear(_draw_buffer, nullptr);
    lv_image_cache_drop(_draw_buffer);
    lv_obj_invalidate(_panel_obj);
}

bool Drawpanel::drawSegment(const lv_point_t &from, const lv_point_t &to)
{
    if (!_panel_obj || !_draw_buffer) return false;
    const int32_t width = _draw_buffer->header.w;
    const int32_t height = _draw_buffer->header.h;
    const int32_t radius = DRAW_STROKE_WIDTH / 2;
    int32_t x = from.x, y = from.y;
    const int32_t dx = std::abs(to.x - x), dy = -std::abs(to.y - y);
    const int32_t sx = x < to.x ? 1 : -1, sy = y < to.y ? 1 : -1;
    int32_t error = dx + dy;

    // Rasterize directly into the packed I1 bitmap. This avoids a color draw
    // layer and stores all strokes in a fixed allocation, regardless of length.
    for (;;) {
        for (int32_t oy = -radius; oy < radius; ++oy) {
            const int32_t py = y + oy;
            if (py < 0 || py >= height) continue;
            auto *row = static_cast<uint8_t *>(lv_draw_buf_goto_xy(_draw_buffer, 0, py));
            for (int32_t ox = -radius; ox < radius; ++ox) {
                const int32_t px = x + ox;
                if (px >= 0 && px < width && ox * ox + oy * oy <= radius * radius) {
                    row[px >> 3] |= static_cast<uint8_t>(0x80U >> (px & 7));
                }
            }
        }
        if (x == to.x && y == to.y) break;
        const int32_t twice_error = 2 * error;
        if (twice_error >= dy) { error += dy; x += sx; }
        if (twice_error <= dx) { error += dx; y += sy; }
    }
    lv_area_t panel;
    lv_obj_get_coords(_panel_obj, &panel);
    lv_area_t dirty = {
        panel.x1 + std::max<int32_t>(0, std::min(from.x, to.x) - radius),
        panel.y1 + std::max<int32_t>(0, std::min(from.y, to.y) - radius),
        panel.x1 + std::min<int32_t>(width - 1, std::max(from.x, to.x) + radius),
        panel.y1 + std::min<int32_t>(height - 1, std::max(from.y, to.y) + radius),
    };
    lv_image_cache_drop(_draw_buffer);
    lv_obj_invalidate_area(_panel_obj, &dirty);
    return true;
}

void Drawpanel::touch_event_cb(lv_event_t *e)
{
    auto *app = static_cast<Drawpanel *>(lv_event_get_user_data(e));
    if (!app || !app->_panel_obj) return;
    const auto code = lv_event_get_code(e);
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        app->_has_prev_point = false;
        return;
    }
    if (code != LV_EVENT_PRESSED && code != LV_EVENT_PRESSING) return;
    if (code == LV_EVENT_PRESSED) app->_has_prev_point = false;
    lv_indev_t *indev = lv_event_get_indev(e);
    if (!indev) return;
    lv_point_t point;
    lv_indev_get_point(indev, &point);
    lv_area_t area;
    lv_obj_get_coords(app->_panel_obj, &area);
    if (point.x < area.x1 || point.x > area.x2 || point.y < area.y1 || point.y > area.y2) {
        app->_has_prev_point = false;
        return;
    }
    point.x -= area.x1;
    point.y -= area.y1;
    if (app->_has_prev_point && point.x == app->_prev_point.x && point.y == app->_prev_point.y) return;
    const lv_point_t from = app->_has_prev_point ? app->_prev_point : point;
    app->_has_prev_point = app->drawSegment(from, point);
    app->_prev_point = point;
}

void Drawpanel::clear_event_cb(lv_event_t *e)
{
    auto *app = static_cast<Drawpanel *>(lv_event_get_user_data(e));
    if (app) app->clearCanvas();
}

void Drawpanel::back_event_cb(lv_event_t *e)
{
    auto *app = static_cast<Drawpanel *>(lv_event_get_user_data(e));
    if (app) app->back();
}

void Drawpanel::root_delete_event_cb(lv_event_t *e)
{
    auto *app = static_cast<Drawpanel *>(lv_event_get_user_data(e));
    if (!app) return;
    app->_root_obj = nullptr;
    app->_panel_obj = nullptr;
    app->_has_prev_point = false;
    // The framework may delete the root first; release storage later in close().
}

} // namespace esp_brookesia::apps
