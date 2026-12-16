#pragma once

#include "lvgl.h"

// Blocks the caller until a double tap anywhere on screen; LVGL keeps running.
void run_display_color_test(lv_display_t *display, lv_indev_t *touch);
