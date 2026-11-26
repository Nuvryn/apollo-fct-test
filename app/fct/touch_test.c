/** @file touch_test.c @brief Five target clicks through the LVGL pointer input driver. */
#include <errno.h>
#include <stdio.h>
#include <lvgl.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include "fct/fct_internal.h"
#include "hal/hal_display.h"
#include "hal/hal_touch.h"
#include "support/lvgl_accel.h"

/* LVGL callbacks and the loop share this state on the single FCT worker.
 * The draw buffer stays in SDRAM to avoid consuming the worker's stack.
 */
static uint16_t s_buffer[HAL_DISPLAY_WIDTH * 40] __attribute__((section("SDRAM1"), aligned(32)));
static const uint16_t s_targets[5][2] = {{70, 70}, {954, 70}, {954, 530}, {70, 530}, {512, 300}};
static lv_obj_t *s_target, *s_status;
static unsigned int s_step;
static bool s_armed, s_pressed;
static int s_error;
static hal_touch_sample_t s_last;

/**
 * @brief Copy an LVGL dirty rectangle to the display and release its draw buffer.
 * @param[in] display LVGL instance; area and pixels describe a packed RGB565 rectangle.
 * @note No return value. Runs synchronously on the worker, records the first error
 *       in s_error, and still signals flush completion so LVGL cannot wait forever.
 */
static void touch_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    struct display_buffer_descriptor desc = {
        .width = (uint16_t) lv_area_get_width(area), .height = (uint16_t) lv_area_get_height(area), .pitch = (uint16_t) lv_area_get_width(area), .buf_size = (size_t) lv_area_get_width(area) * lv_area_get_height(area) * sizeof(uint16_t)};
    int result = display_write(DEVICE_DT_GET(DT_NODELABEL(ltdc)), (uint16_t) area->x1,
        (uint16_t) area->y1, &desc, pixels);
    if (result != 0 && s_error == 0)
    {
        s_error = result;
    }
    lv_display_flush_ready(display);
}

/**
 * @brief Adapt HAL samples into LVGL pointer events and update the coordinate label.
 * @param[in] indev Unused LVGL device; data receives the current pointer state.
 * @note No return value. Worker callback; waits for an initial release before
 *       accepting presses, preventing a finger held during startup from counting.
 *       Read errors are latched in s_error and reported as released input.
 */
static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void) indev;
    hal_touch_sample_t sample = {0};
    int result = hal_touch_read(&sample);
    if (result != 0)
    {
        if (s_error == 0)
        {
            s_error = result;
        }
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = s_last.x;
        data->point.y = s_last.y;
        return;
    }
    if (!s_armed)
    {
        if (!sample.pressed)
        {
            s_armed = true;
        }
        data->state = LV_INDEV_STATE_RELEASED;
        data->point.x = 0;
        data->point.y = 0;
        return;
    }
    data->point.x = sample.x;
    data->point.y = sample.y;
    data->state = sample.pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
    if (sample.pressed != s_pressed)
    {
        fct_output("Touch %s x=%u y=%u contacts=%u", sample.pressed ? "DOWN" : "UP",
            sample.x, sample.y, sample.contacts);
    }
    if (sample.pressed != s_last.pressed || sample.x != s_last.x || sample.y != s_last.y)
    {
        lv_label_set_text_fmt(s_status, "Target %u/5 | x=%u y=%u | %s | contacts=%u",
            s_step < 5U ? s_step + 1U : 5U, sample.x, sample.y,
            sample.pressed ? "DOWN" : "UP", sample.contacts);
    }
    s_pressed = sample.pressed;
    s_last = sample;
}

/**
 * @brief Advance the five-position sequence after LVGL recognizes a target click.
 * @param[in] event Unused click event.
 * @note No return value. Worker callback; progress uses LVGL hit testing and
 *       release semantics rather than accepting any raw touch coordinate.
 */
static void target_clicked(lv_event_t *event)
{
    (void) event;
    if (s_step >= 5U)
    {
        return;
    }
    fct_output("Touch target %u/5 clicked at x=%u y=%u", s_step + 1U, s_last.x, s_last.y);
    s_step++;
    if (s_step < 5U)
    {
        lv_obj_set_pos(s_target, s_targets[s_step][0] - 45, s_targets[s_step][1] - 45);
    }
}

/**
 * @brief Identify the touch controller, require five target clicks and confirm alignment.
 * @param[in,out] context Worker case context for deadlines and result text.
 * @return 0 after clicks, operator confirmation and cleanup, or a negative error.
 * @note Owns the LVGL display/input during the case. Deletes input before display
 *       objects so callbacks cannot access freed labels or targets; blanks on exit.
 */
int fct_run_touch(fct_context_t *context)
{
    hal_touch_info_t info;
    int result = hal_touch_init(&info);
    if (info.controller[0] == 'G')
    {
        fct_output("GT range: runtime=%ux%u selected=%ux%u source=%s cfg=%ux%u cfg_error=%d fw=0x%04x",
            info.runtime_width, info.runtime_height, info.raw_width, info.raw_height, info.range_from_runtime ? "runtime" : "config/invalid",
            info.config_width, info.config_height, info.config_error, info.version);
    }
    if (result != 0)
    {
        fct_output("Touch identification failed: %d id=%s addr=0x%02x raw=%ux%u (PH6/PI3/PI8/PH7)",
            result, info.controller, info.address, info.raw_width, info.raw_height);
        return result;
    }
    fct_output("Touch %s addr=0x%02x version=0x%04x raw=%ux%u -> 1024x600 swap_xy=%u",
        info.controller, info.address, info.version, info.raw_width, info.raw_height, info.swap_xy ? 1U : 0U);
    result = hal_display_ready();
    if (result != 0)
    {
        return result;
    }
    fct_lvgl_init();
    support_lvgl_accel_reset_stats();
    result = support_lvgl_accel_select(false);
    if (result != 0)
    {
        return result;
    }
    lv_display_t *display = lv_display_create(HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT);
    if (display == NULL)
    {
        return -ENOMEM;
    }
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, s_buffer, NULL, sizeof(s_buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, touch_flush);
    lv_obj_t *screen = lv_display_get_screen_active(display);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x102030), 0);
    lv_obj_t *title = lv_label_create(screen);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_label_set_text(title, "Release finger, then tap and release each green target");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 120);
    s_status = lv_label_create(screen);
    lv_obj_set_style_text_color(s_status, lv_color_white(), 0);
    lv_obj_set_style_text_font(s_status, &lv_font_montserrat_20, 0);
    lv_label_set_text(s_status, "Waiting for all fingers released; target 1/5");
    lv_obj_align(s_status, LV_ALIGN_TOP_MID, 0, 155);
    s_target = lv_obj_create(screen);
    lv_obj_set_size(s_target, 90, 90);
    lv_obj_set_style_bg_color(s_target, lv_color_hex(0x40c080), 0);
    lv_obj_set_style_radius(s_target, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_pos(s_target, s_targets[0][0] - 45, s_targets[0][1] - 45);
    lv_obj_remove_flag(s_target, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(s_target, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(s_target, target_clicked, LV_EVENT_CLICKED, NULL);
    s_step = 0;
    s_error = 0;
    s_armed = false;
    s_pressed = false;
    s_last = (hal_touch_sample_t){0};
    lv_indev_t *input = lv_indev_create();
    if (input == NULL)
    {
        lv_display_delete(display);
        return -ENOMEM;
    }
    lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
    lv_indev_set_display(input, display);
    lv_indev_set_read_cb(input, touch_read);
    fct_output("Release all fingers, then click five targets (four corners and center)");
    lv_refr_now(display);
    result = s_error == 0 ? hal_display_blanking(false) : s_error;
    while (result == 0 && s_step < 5U)
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            break;
        }
        (void) lv_timer_handler();
        result = s_error;
        if (result == 0)
        {
            result = fct_sleep(context, 10);
        }
    }
    /* Stop polling before deleting the objects referenced by the read callback. */
    lv_indev_delete(input);
    if (result == 0)
    {
        lv_obj_add_flag(s_target, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(s_status, "All five targets clicked; confirm visual alignment in serial shell");
        lv_refr_now(display);
        result = s_error;
        if (result == 0)
        {
            fct_output("Five LVGL clicks detected; fct confirm pass|fail");
            result = fct_wait_confirmation(context);
        }
    }
    lv_display_delete(display);
    s_target = NULL;
    s_status = NULL;
    int cleanup = hal_display_blanking(true);
    if (result == 0)
    {
        result = cleanup;
    }
    (void) snprintf(context->reason, sizeof(context->reason), "%s: five press/release LVGL clicks confirmed", info.controller);
    return result;
}
