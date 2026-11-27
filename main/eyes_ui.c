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
typedef struct {
    lv_obj_t *bridge;
    lv_obj_t *nostril[2];
    lv_obj_t *mouth;
    lv_obj_t *tongue;
    lv_obj_t *ear[2];
    lv_obj_t *ear_inner[2];
} face_parts_t;

enum { PART_EYES = 1, PART_NOSE = 2, PART_MOUTH = 4, PART_EARS = 8 };
enum { MOOD_NEUTRAL, MOOD_HAPPY, MOOD_SURPRISED, MOOD_SLEEPY, MOOD_CURIOUS,
       MOOD_SAD, MOOD_ANGRY, MOOD_LOVE, MOOD_CONFUSED, MOOD_EXCITED,
       MOOD_LISTENING, MOOD_THINKING, MOOD_SPEAKING, MOOD_COUNT };

static eye_t eyes[2];
static face_parts_t face;
static uint32_t start_tick, previous_tick, last_touch_tick;
static bool has_touch;
static int touch_x, touch_y, current_mood = -1;
static float gaze_x, gaze_y, open_height = 128, brow_y = 42;
static int state_mood = -1, expression_mood = -1;
static const char *layout_names[] = {"eyes", "nose", "eyes_nose", "mouth", "eyes_mouth", "nose_mouth", "face", "ears", "eyes_ears", "nose_ears", "eyes_nose_ears", "mouth_ears", "eyes_mouth_ears", "nose_mouth_ears", "full"};
static const uint8_t layout_parts[] = {1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
static const char *moods[MOOD_COUNT] = {"neutral", "happy", "surprised", "sleepy", "curious", "sad", "angry", "love", "confused", "excited", "listening", "thinking", "speaking"};
static const char *state_names[] = {"auto", "idle", "speaking", "listening", "thinking"};
static int layout_index;
static uint32_t expression_tick;
static int style;
static uint8_t layout_mask(void) { return layout_parts[layout_index]; }
static uint32_t palette_color(unsigned part)
{
    static const uint32_t colors[4][4] = {
        {0x04788d, 0x18bfd0, 0x62dce7, 0x8cd8df},
        {0x985300, 0xffbc42, 0xffd685, 0xffbc86},
        {0x8d315b, 0xff76a5, 0xff9fbd, 0xffb0b7},
        {0x424b52, 0xaab6bf, 0xd6e0e5, 0xc2c9cc}
    };
    return colors[style & 3][part & 3];
}
static int mood_from_name(const char *value)
{
    for (int i = 0; i < MOOD_COUNT; i++) if (!strcmp(value, moods[i])) return i;
    return -1;
}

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
            if (!strcmp(value, "idle")) state_mood = MOOD_NEUTRAL;
            else if (!strcmp(value, "listening")) state_mood = MOOD_LISTENING;
            else if (!strcmp(value, "thinking")) state_mood = MOOD_THINKING;
            else if (!strcmp(value, "speaking")) state_mood = MOOD_SPEAKING;
            else if (!strcmp(value, "auto")) state_mood = -1;
            int mode = !strcmp(value,"auto") ? 0 : !strcmp(value,"idle") ? 1 : !strcmp(value,"speaking") ? 2 : !strcmp(value,"listening") ? 3 : !strcmp(value,"thinking") ? 4 : -1;
            connectivity_publish_display_state(NULL, NULL, mode >= 0 ? state_names[mode] : NULL, NULL);
        } else if (!strcmp(command, "expression")) {
            int next = mood_from_name(value);
            if (next >= 0) { expression_mood = next; expression_tick = lv_tick_get(); }
            else if (!strcmp(value, "clear")) expression_mood = -1;
            if (!strcmp(value, "clear")) connectivity_publish_display_state(NULL, NULL, NULL, "clear");
        } else if (!strcmp(command, "style")) {
            int next = !strcmp(value, "ocean") ? 0 : !strcmp(value, "amber") ? 1 : !strcmp(value, "rose") ? 2 : !strcmp(value, "mono") ? 3 : -1;
            if (next >= 0 && next != style) {
                style = next;
                for (unsigned i = 0; i < 2; i++) {
                    lv_obj_set_style_bg_color(eyes[i].iris_edge, lv_color_hex(palette_color(0)), 0);
                    lv_obj_set_style_bg_color(eyes[i].iris, lv_color_hex(palette_color(1)), 0);
                    lv_obj_set_style_bg_color(eyes[i].brow, lv_color_hex(palette_color(2)), 0);
                }
                lv_obj_set_style_bg_color(face.bridge, lv_color_hex(palette_color(3)), 0);
                for (unsigned i = 0; i < 2; i++) {
                    lv_obj_set_style_bg_color(face.ear[i], lv_color_hex(palette_color(2)), 0);
                    lv_obj_set_style_bg_color(face.ear_inner[i], lv_color_hex(palette_color(0)), 0);
                }
                connectivity_publish_display_state((const char *[]){"ocean","amber","rose","mono"}[style], NULL, NULL, NULL);
            }
        } else if (!strcmp(command, "layout")) {
            for (int i = 0; i < sizeof(layout_names) / sizeof(layout_names[0]); i++) if (!strcmp(value, layout_names[i])) {
                layout_index = i;
                connectivity_publish_display_state(NULL, layout_names[i], NULL, NULL);
                break;
            }
        }
    }
    if (expression_mood >= 0 && lv_tick_elaps(expression_tick) >= 3000) expression_mood = -1;
    unsigned mood = expression_mood >= 0 ? expression_mood : state_mood >= 0 ? state_mood :
        (uint8_t[]){MOOD_CURIOUS, MOOD_HAPPY, MOOD_EXCITED, MOOD_SLEEPY, MOOD_NEUTRAL}[(elapsed / 7000) % 5];
    uint32_t t = elapsed % 7000;
    if ((int)mood != current_mood) {
        current_mood = mood;
        ESP_LOGI("eyes", "Expression: %s", moods[mood]);
    }
    float target_x = 14.0f * sinf(elapsed * 0.0020f);
    float target_y = 6.0f * sinf(elapsed * 0.0015f);
    float target_h = 128, target_brow = 42;
    if (mood == MOOD_HAPPY || mood == MOOD_LOVE) { target_h = 106; target_brow = 44; }
    else if (mood == MOOD_SURPRISED || mood == MOOD_EXCITED) { target_h = 146; target_brow = 29; }
    else if (mood == MOOD_SLEEPY) { target_h = 62; target_brow = 57; }
    else if (mood == MOOD_SAD) { target_h = 94; target_brow = 31; target_y = 9; }
    else if (mood == MOOD_ANGRY) { target_h = 93; target_brow = 58; }
    else if (mood == MOOD_LISTENING) { target_h = 136 + 5 * sinf(elapsed * 0.006f); }
    else if (mood == MOOD_THINKING) { target_x = -15; target_y = -12; }
    else if (mood == MOOD_CONFUSED) { target_x = 16 * sinf(elapsed * 0.004f); target_y = -5; }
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
    uint8_t parts = layout_mask();
    bool compact = (parts & (PART_NOSE | PART_MOUTH)) != 0;
    if (compact && target_h > 102) target_h = 102;
    int eye_cy = compact ? 76 : 139;
    for (unsigned i = 0; i < 2; i++) {
        const int cx = i == 0 ? 130 : 350;
        const int cy = eye_cy;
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
        if ((mood == MOOD_HAPPY || mood == MOOD_LOVE) && h > 50) {
            lv_obj_set_size(eyes[i].lid, width, 15);
            lv_obj_set_pos(eyes[i].lid, 0, h - 9);
            lv_obj_remove_flag(eyes[i].lid, LV_OBJ_FLAG_HIDDEN);
        } else lv_obj_add_flag(eyes[i].lid, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(eyes[i].brow, 102, 11);
        lv_obj_set_pos(eyes[i].brow, cx - 51, (int)brow_y);
        if (parts & PART_EYES) lv_obj_remove_flag(eyes[i].sclera, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(eyes[i].sclera, LV_OBJ_FLAG_HIDDEN);
        if (parts & PART_EYES) lv_obj_remove_flag(eyes[i].brow, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(eyes[i].brow, LV_OBJ_FLAG_HIDDEN);
        lv_obj_invalidate(eyes[i].sclera);
    }
    int cx = 240;
    if (face.bridge) {
        int nose_y = compact ? 143 : 136;
        bool nose_only = (parts & (PART_EYES | PART_MOUTH)) == 0;
        int nw = nose_only ? 48 : 20, nh = nose_only ? 58 : 32;
        lv_obj_set_size(face.bridge, nw, nh);
        lv_obj_set_pos(face.bridge, cx - nw / 2, nose_y - nh / 2);
        for (int i = 0; i < 2; i++) {
            int sw = nose_only ? 14 : 7, sh = nose_only ? 8 : 5;
            lv_obj_set_size(face.nostril[i], sw, sh);
            lv_obj_set_pos(face.nostril[i], cx + (i ? 4 : -sw - 4), nose_y + nh / 4);
            if (parts & PART_NOSE) lv_obj_remove_flag(face.nostril[i], LV_OBJ_FLAG_HIDDEN);
            else lv_obj_add_flag(face.nostril[i], LV_OBJ_FLAG_HIDDEN);
        }
        if (parts & PART_NOSE) lv_obj_remove_flag(face.bridge, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(face.bridge, LV_OBJ_FLAG_HIDDEN);
    }
    if (face.mouth) {
        bool mouth_only = (parts & (PART_EYES | PART_NOSE)) == 0;
        int mx = mood == MOOD_HAPPY || mood == MOOD_LOVE || mood == MOOD_EXCITED ? 88 :
                 mood == MOOD_SURPRISED ? 42 : mood == MOOD_SAD ? 68 : 60;
        int mh = mood == MOOD_SURPRISED ? 36 : mood == MOOD_ANGRY ? 15 :
                 mood == MOOD_HAPPY || mood == MOOD_LOVE ? 17 : 7;
        if (mood == MOOD_SPEAKING) mh = 12 + (int)(12 * (0.5f + 0.5f * sinf(elapsed * 0.018f)));
        if (mouth_only) { mx = mood == MOOD_SURPRISED ? 104 : 160; mh = mood == MOOD_SURPRISED ? 94 : 30; }
        int mouth_y = compact ? 218 : 139;
        lv_obj_set_size(face.mouth, mx, mh);
        lv_obj_set_style_radius(face.mouth, mx / 2, 0);
        lv_obj_set_pos(face.mouth, cx - mx / 2, mouth_y - mh / 2);
        if (parts & PART_MOUTH) lv_obj_remove_flag(face.mouth, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(face.mouth, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_size(face.tongue, mx / 3, mh > 12 ? mh / 4 : 2);
        lv_obj_set_pos(face.tongue, (mx - mx / 3) / 2, mh - (mh > 12 ? mh / 3 : 3));
        if ((parts & PART_MOUTH) && mh > 18) lv_obj_remove_flag(face.tongue, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(face.tongue, LV_OBJ_FLAG_HIDDEN);
    }
    for (int i = 0; i < 2; i++) {
        int x = i ? 420 : 22;
        lv_obj_set_pos(face.ear[i], x, compact ? 47 : 98);
        lv_obj_set_pos(face.ear_inner[i], x + 10, (compact ? 47 : 98) + 13);
        if (parts & PART_EARS) {
            lv_obj_remove_flag(face.ear[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_remove_flag(face.ear_inner[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(face.ear[i], LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(face.ear_inner[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void example_lvgl_demo_ui(lv_display_t *disp)
{
    style = connectivity_default_style() ? 1 : 0;
    const char *configured_layout = connectivity_default_layout();
    for (int i = 0; i < sizeof(layout_names) / sizeof(layout_names[0]); i++) if (!strcmp(configured_layout, layout_names[i])) layout_index = i;
    lv_obj_t *screen = lv_display_get_screen_active(disp);
    lv_obj_set_style_bg_color(screen, lv_color_hex(BG_COLOR), 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_remove_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
    for (unsigned i = 0; i < 2; i++) {
        eyes[i].sclera = shape(screen, EYE_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].iris_edge = shape(eyes[i].sclera, palette_color(0), LV_RADIUS_CIRCLE);
        eyes[i].iris = shape(eyes[i].iris_edge, palette_color(1), LV_RADIUS_CIRCLE);
        eyes[i].pupil = shape(eyes[i].iris_edge, PUPIL_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].highlight = shape(eyes[i].iris_edge, HIGHLIGHT_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].spark = shape(eyes[i].iris_edge, HIGHLIGHT_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].lid = shape(eyes[i].sclera, BG_COLOR, LV_RADIUS_CIRCLE);
        eyes[i].brow = shape(screen, palette_color(2), LV_RADIUS_CIRCLE);
    }
    face.bridge = shape(screen, palette_color(3), LV_RADIUS_CIRCLE);
    for (int i = 0; i < 2; i++) face.nostril[i] = shape(screen, 0x183039, LV_RADIUS_CIRCLE);
    face.mouth = shape(screen, 0xd96878, LV_RADIUS_CIRCLE);
    face.tongue = shape(face.mouth, 0xffa0a7, LV_RADIUS_CIRCLE);
    for (int i = 0; i < 2; i++) {
        face.ear[i] = shape(screen, palette_color(2), LV_RADIUS_CIRCLE);
        face.ear_inner[i] = shape(screen, palette_color(0), LV_RADIUS_CIRCLE);
        lv_obj_set_size(face.ear[i], 38, 76); lv_obj_set_size(face.ear_inner[i], 18, 48);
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
