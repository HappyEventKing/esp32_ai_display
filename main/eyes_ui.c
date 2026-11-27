/* Expressive eyes for the 480x272 RGB panel. */
#include <stdint.h>
#include <math.h>
#include "lvgl.h"
#include "esp_log.h"
#include "connectivity.h"
#include <string.h>

#define BG_COLOR 0x07111f
#define EYE_COLOR 0xe8f7f4
#define IRIS_EDGE 0x04788d
#define IRIS_COLOR 0x18bfd0
#define PUPIL_COLOR 0x061827
#define HIGHLIGHT_COLOR 0xffffff

typedef struct {
    lv_obj_t *sclera;
    lv_obj_t *iris_edge;
    lv_obj_t *iris;
    lv_obj_t *pupil;
    lv_obj_t *highlight;
    lv_obj_t *spark;
    lv_obj_t *lid;
    lv_obj_t *brow;
} eye_t;

static eye_t eyes[2];
static uint32_t start_tick, previous_tick, last_touch_tick;
static bool has_touch;
static int touch_x, touch_y, current_mood = -1;
static float gaze_x, gaze_y, open_height = 128, brow_y = 42;
static int state_mood = -1, expression_mood = -1;
static uint32_t expression_tick;
static int style;
static const char *moods[] = {"curious", "happy", "surprised", "sleepy"};
static const char *mode_names[] = {"auto", "idle", "speaking", "listening", "thinking"};

static lv_obj_t *shape(lv_obj_t *parent, uint32_t color, int radius)
{
    lv_obj_t *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_style_bg_color(obj, lv_color_hex(color), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(obj, radius, 0);
    lv_obj_remove_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    return obj;
}

static float ease(float t)
{
    if (t < 0) return 0;
    if (t > 1) return 1;
    return t * t * (3 - 2 * t);
}

static float blink(uint32_t t, uint32_t at)
{
    if (t < at || t >= at + 240) return 1;
    uint32_t dt = t - at;
    return dt < 90 ? 1 - ease(dt / 90.0f) : ease((dt - 90) / 150.0f);
}

static void animate_eyes(lv_timer_t *timer)
{
    (void)timer;
    uint32_t elapsed = lv_tick_elaps(start_tick);
    uint32_t dt = elapsed - previous_tick;
    previous_tick = elapsed;
    if (dt > 100) dt = 100;
    float alpha = 1.0f - powf(0.86f, dt / 33.0f);
    char command[24], value[48];
    while (connectivity_next_command(command, sizeof(command), value, sizeof(value))) {
        if (!strcmp(command, "state")) {
            if (!strcmp(value, "idle")) state_mood = 0;
            else if (!strcmp(value, "listening")) state_mood = 2;
            else if (!strcmp(value, "thinking")) state_mood = 0;
            else if (!strcmp(value, "speaking")) state_mood = 1;
            else if (!strcmp(value, "auto")) state_mood = -1;
            const char *mode = !strcmp(value, "idle") ? mode_names[1] :
                !strcmp(value, "speaking") ? mode_names[2] : !strcmp(value, "listening") ? mode_names[3] :
                !strcmp(value, "thinking") ? mode_names[4] : !strcmp(value, "auto") ? mode_names[0] : NULL;
            connectivity_publish_display_state(NULL, mode, NULL);
        } else if (!strcmp(command, "expression")) {
            for (int i = 0; i < 4; i++) if (!strcmp(value, moods[i])) {
                expression_mood = i; expression_tick = lv_tick_get(); break;
            }
            if (!strcmp(value, "clear")) expression_mood = -1;
            if (!strcmp(value, "clear")) connectivity_publish_display_state(NULL, NULL, "clear");
        } else if (!strcmp(command, "style")) {
            int next = !strcmp(value, "ocean") ? 0 : !strcmp(value, "amber") ? 1 : -1;
            if (next >= 0 && next != style) {
                style = next;
                for (unsigned i = 0; i < 2; i++) {
                    lv_obj_set_style_bg_color(eyes[i].iris_edge, lv_color_hex(style ? 0x985300 : IRIS_EDGE), 0);
                    lv_obj_set_style_bg_color(eyes[i].iris, lv_color_hex(style ? 0xffbc42 : IRIS_COLOR), 0);
                    lv_obj_set_style_bg_color(eyes[i].brow, lv_color_hex(style ? 0xffd685 : 0x62dce7), 0);
                }
                connectivity_publish_display_state(style ? "amber" : "ocean", NULL, NULL);
            }
        }
    }
    if (expression_mood >= 0 && lv_tick_elaps(expression_tick) >= 3000) expression_mood = -1;
    unsigned mood = expression_mood >= 0 ? expression_mood : state_mood >= 0 ? state_mood : (elapsed / 7000) % 4;
    uint32_t t = elapsed % 7000;
    if ((int)mood != current_mood) {
        current_mood = mood;
        ESP_LOGI("eyes", "Expression: %s", moods[mood]);
    }
    float target_x = 14.0f * sinf(elapsed * 0.0020f);
    float target_y = 6.0f * sinf(elapsed * 0.0015f);
    float target_h = 128, target_brow = 42;
    if (mood == 1) { target_h = 105; target_brow = 44; }
    else if (mood == 2) { target_h = 146; target_brow = 29; }
    else if (mood == 3) { target_h = 62; target_brow = 57; }
    if (has_touch && lv_tick_elaps(last_touch_tick) < 1200) {
        target_x = ((float)touch_x - 239.5f) / 239.5f * 28.0f;
        target_y = ((float)touch_y - 135.5f) / 135.5f * 18.0f;
    } else has_touch = false;
    gaze_x += (target_x - gaze_x) * alpha;
    gaze_y += (target_y - gaze_y) * alpha;
    open_height += (target_h - open_height) * alpha;
    brow_y += (target_brow - brow_y) * alpha;
    float openness = blink(t, 600) * blink(t, 5050);
    int h = 8 + (int)((open_height - 8) * openness);
    if (h < 8) h = 8;
    for (unsigned i = 0; i < 2; i++) {
        const int cx = i == 0 ? 130 : 350;
        const int cy = 139;
        const int width = 154;
        lv_obj_set_size(eyes[i].sclera, width, h);
        lv_obj_set_pos(eyes[i].sclera, cx - width / 2, cy - h / 2);
        int iris_size = h - 18;
        if (iris_size > 68) iris_size = 68;
        if (iris_size < 22) iris_size = 22;
        if (h >= 46) {
            // Keep the iris inside the oval even at the extremes of gaze.
            int max_x = (width - iris_size) / 2 - 14;
            int max_y = (h - iris_size) / 2 - 5;
            int dx = (int)gaze_x, dy = (int)gaze_y;
            if (dx > max_x) dx = max_x;
            if (dx < -max_x) dx = -max_x;
            if (dy > max_y) dy = max_y;
            if (dy < -max_y) dy = -max_y;
            lv_obj_set_size(eyes[i].iris_edge, iris_size, iris_size);
            lv_obj_set_pos(eyes[i].iris_edge, (width - iris_size) / 2 + dx, (h - iris_size) / 2 + dy);
            lv_obj_set_size(eyes[i].iris, iris_size - 8, iris_size - 8);
            lv_obj_set_pos(eyes[i].iris, 4, 4);
            int pupil_size = iris_size * (mood == 2 ? 56 : 48) / 100;
            lv_obj_set_size(eyes[i].pupil, pupil_size, pupil_size);
            lv_obj_set_pos(eyes[i].pupil, (iris_size - pupil_size) / 2, (iris_size - pupil_size) / 2);
            lv_obj_set_size(eyes[i].highlight, iris_size / 5, iris_size / 5);
            lv_obj_set_pos(eyes[i].highlight, iris_size / 4, iris_size / 5);
            lv_obj_set_size(eyes[i].spark, iris_size / 10, iris_size / 10);
            lv_obj_set_pos(eyes[i].spark, iris_size * 2 / 3, iris_size * 2 / 3);
            lv_obj_remove_flag(eyes[i].iris_edge, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(eyes[i].iris_edge, LV_OBJ_FLAG_HIDDEN);
        // Lower eyelids and brows make expression changes visible without transparency layers.
        if (mood == 1 && h > 50) {
            lv_obj_set_size(eyes[i].lid, width, 15);
            lv_obj_set_pos(eyes[i].lid, 0, h - 9);
            lv_obj_remove_flag(eyes[i].lid, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(eyes[i].lid, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(eyes[i].brow, 102, 11);
        lv_obj_set_pos(eyes[i].brow, cx - 51, (int)brow_y);
        lv_obj_invalidate(eyes[i].sclera);
    }
}

void example_lvgl_demo_ui(lv_display_t *disp)
{
    style = connectivity_default_style() ? 1 : 0;
    lv_obj_t *screen = lv_display_get_screen_active(disp);
    lv_obj_set_style_bg_color(screen, lv_color_hex(BG_COLOR), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    for (unsigned i = 0; i < 2; i++) {
        eyes[i].sclera = shape(screen, EYE_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].iris_edge = shape(eyes[i].sclera, style ? 0x985300 : IRIS_EDGE, LV_RADIUS_CIRCLE);
        eyes[i].iris = shape(eyes[i].iris_edge, style ? 0xffbc42 : IRIS_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].pupil = shape(eyes[i].iris_edge, PUPIL_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].highlight = shape(eyes[i].iris_edge, HIGHLIGHT_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].spark = shape(eyes[i].iris_edge, HIGHLIGHT_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].lid = shape(eyes[i].sclera, BG_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].brow = shape(screen, style ? 0xffd685 : 0x62dce7, LV_RADIUS_CIRCLE);
    }
    start_tick = lv_tick_get();
    animate_eyes(NULL);
    lv_timer_create(animate_eyes, CONFIG_LV_DEF_REFR_PERIOD, NULL);
}

// Called with the LVGL mutex held. Keep looking at the last point briefly after release.
void example_touch_update(bool pressed, int x, int y, const char *status)
{
    (void)status;
    if (pressed) {
        touch_x = x;
        touch_y = y;
        last_touch_tick = lv_tick_get();
        has_touch = true;
    }
}
