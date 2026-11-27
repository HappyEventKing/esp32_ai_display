/* Adapted from the ESP-IDF RGB LCD example (CC0-1.0). */
#include "lvgl.h"
#include "esp_log.h"

static lv_obj_t *screen;
static lv_obj_t *label;
static unsigned phase;
static lv_obj_t *touch_label;
static lv_obj_t *touch_marker;
static const unsigned colors[] = {0xffffff, 0xff0000, 0x00ff00, 0x0000ff};
static const char *names[] = {"WHITE", "RED", "GREEN", "BLUE"};

static void next_color(lv_timer_t *timer)
{
    (void)timer;
    lv_obj_set_style_bg_color(screen, lv_color_hex(colors[phase]), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(label, phase == 3 ? lv_color_white() : lv_color_black(), 0);
    lv_label_set_text_fmt(label, "RGB DISPLAY TEST\n480 x 272\n%s", names[phase]);
    lv_obj_center(label);
    ESP_LOGI("color_test", "Full-screen %s", names[phase]);
    phase = (phase + 1) % 4;
}

void example_lvgl_demo_ui(lv_display_t *disp)
{
    screen = lv_display_get_screen_active(disp);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    label = lv_label_create(screen);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
    touch_label = lv_label_create(screen);
    lv_obj_set_style_bg_color(touch_label, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(touch_label, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(touch_label, lv_color_white(), 0);
    lv_obj_align(touch_label, LV_ALIGN_BOTTOM_MID, 0, -6);
    lv_label_set_text(touch_label, "TOUCH: waiting");
    touch_marker = lv_obj_create(screen);
    lv_obj_remove_style_all(touch_marker);
    lv_obj_set_size(touch_marker, 22, 22);
    lv_obj_set_style_radius(touch_marker, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(touch_marker, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(touch_marker, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(touch_marker, 3, 0);
    lv_obj_set_style_border_color(touch_marker, lv_color_hex(0xffff00), 0);
    lv_obj_add_flag(touch_marker, LV_OBJ_FLAG_HIDDEN);
    next_color(NULL);
    lv_timer_create(next_color, 3000, NULL);
}

// Caller holds the LVGL mutex; coordinates are raw FT7511 coordinates.
void example_touch_update(bool pressed, int x, int y, const char *status)
{
    if (pressed) {
        lv_obj_set_pos(touch_marker, x - 11, y - 11);
        lv_obj_remove_flag(touch_marker, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text_fmt(touch_label, "TOUCH: x=%d y=%d", x, y);
    } else {
        lv_obj_add_flag(touch_marker, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(touch_label, status);
    }
}
