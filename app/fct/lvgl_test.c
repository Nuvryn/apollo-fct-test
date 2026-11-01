/** @file lvgl_test.c @brief Fixed-workload LVGL software draw / DMA2D flush comparison. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <lvgl.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include "fct/fct_internal.h"
#include "hal/hal_display.h"

#define UI_FRAMES 60U
/* NOLOAD SDRAM region: first accessed only after hal_display_ready(). */
static uint16_t s_buffer[HAL_DISPLAY_WIDTH * HAL_DISPLAY_HEIGHT]
    __attribute__((section("SDRAM1"), aligned(32)));
static uint16_t s_verify[HAL_DISPLAY_WIDTH];
static bool s_initialized;
static bool s_dma;
static int s_flush_error;
static uint64_t s_flush_cycles;
static unsigned int s_flushes;
static bool s_measuring;

static void ui_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    uint32_t start = k_cycle_get_32();
    int result = -EINVAL;
    /* FULL mode deliberately gives both paths identical full-screen work. */
    if (area->x1 == 0 && area->y1 == 0 && area->x2 == HAL_DISPLAY_WIDTH - 1 &&
        area->y2 == HAL_DISPLAY_HEIGHT - 1)
    {
        if (s_dma)
        {
            result = hal_display_dma2d_rows(0, (const uint16_t *) pixels, HAL_DISPLAY_HEIGHT / 2);
            if (result == 0)
            {
                result = hal_display_dma2d_rows(HAL_DISPLAY_HEIGHT / 2,
                    (const uint16_t *) pixels + HAL_DISPLAY_WIDTH * (HAL_DISPLAY_HEIGHT / 2),
                    HAL_DISPLAY_HEIGHT / 2);
            }
        }
        else
        {
            struct display_buffer_descriptor desc = {
                .buf_size = sizeof(s_buffer) / 2, .width = HAL_DISPLAY_WIDTH,
                .height = HAL_DISPLAY_HEIGHT / 2, .pitch = HAL_DISPLAY_WIDTH};
            /* Split writes prevent LTDC's full-frame pointer-swap optimization:
             * both modes must copy into the same driver-owned framebuffer. */
            result = display_write(DEVICE_DT_GET(DT_NODELABEL(ltdc)), 0, 0, &desc, pixels);
            if (result == 0)
            {
                result = display_write(DEVICE_DT_GET(DT_NODELABEL(ltdc)), 0,
                    HAL_DISPLAY_HEIGHT / 2, &desc, pixels + sizeof(s_buffer) / 2);
            }
        }
    }
    if (s_measuring)
    {
        s_flush_cycles += (uint32_t) (k_cycle_get_32() - start);
        s_flushes++;
    }
    if (result != 0 && s_flush_error == 0)
    {
        s_flush_error = result;
    }
    /* Synchronous paths: source can only be reused after transfer completion. */
    lv_display_flush_ready(display);
}

/* During rendering the average describes completed frames; DONE includes all 60. */
static void ui_stats(lv_obj_t *label, bool dma, unsigned int frame,
    unsigned int completed, uint64_t cycles, uint64_t flush_cycles, bool done)
{
    char text[192];
    uint64_t us = k_cyc_to_us_floor64(cycles);
    uint64_t flush_us = k_cyc_to_us_floor64(flush_cycles);
    uint64_t fps10 = us == 0U ? 0U : (uint64_t) completed * 10000000U / us;
    (void) snprintf(text, sizeof(text),
        "%s | Frame %u/%u | %s\nProcessing FPS: %llu.%llu | avg frame: %llu us | avg flush: %llu us",
        dma ? "DMA2D copy" : "CPU copy", frame, UI_FRAMES, done ? "DONE" : "RUN (average of prior frames)",
        (unsigned long long) (fps10 / 10U), (unsigned long long) (fps10 % 10U),
        (unsigned long long) (completed == 0U ? 0U : us / completed),
        (unsigned long long) (completed == 0U ? 0U : flush_us / completed));
    lv_label_set_text(label, text);
}

static int ui_run(fct_context_t *context, bool dma)
{
    int result = hal_display_ready();
    if (result != 0)
    {
        return result;
    }
    if (!s_initialized)
    {
        lv_init();
        lv_tick_set_cb(k_uptime_get_32);
        s_initialized = true;
    }
    lv_display_t *display = lv_display_create(HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT);
    if (display == NULL)
    {
        return -ENOMEM;
    }
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(display, s_buffer, NULL, sizeof(s_buffer), LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(display, ui_flush);
    lv_obj_t *screen = lv_display_get_screen_active(display);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x102030), 0);
    lv_obj_t *title = lv_label_create(screen);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_label_set_text(title, "Apollo / LVGL 9.5 / RGB565 / 1024 x 600");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t *tiles[12];
    for (unsigned int i = 0; i < 12U; i++)
    {
        tiles[i] = lv_obj_create(screen);
        lv_obj_set_size(tiles[i], 180, 100);
        lv_obj_set_style_radius(tiles[i], 12, 0);
        lv_obj_set_style_border_width(tiles[i], 0, 0);
        lv_obj_set_style_bg_color(tiles[i], lv_color_hex(0x204080U + i * 0x0c0603U), 0);
    }
    lv_obj_t *caption = lv_label_create(screen);
    lv_obj_set_style_text_font(caption, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(caption, lv_color_white(), 0);
    lv_obj_set_width(caption, HAL_DISPLAY_WIDTH - 32);
    lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, -12);
    s_dma = dma;
    s_flush_error = 0;
    s_flush_cycles = 0;
    s_flushes = 0;
    s_measuring = true;
    uint64_t total_cycles = 0;
    result = hal_display_blanking(false);
    for (unsigned int frame = 0; result == 0 && frame < UI_FRAMES; frame++)
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            break;
        }
        uint32_t start = k_cycle_get_32();
        ui_stats(caption, dma, frame + 1U, frame, total_cycles, s_flush_cycles, false);
        for (unsigned int i = 0; i < 12U; i++)
        {
            lv_obj_set_pos(tiles[i], 70 + (int) (i % 4U) * 240 + (int) (frame % 20U),
                95 + (int) (i / 4U) * 135);
        }
        lv_obj_invalidate(screen);
        lv_refr_now(display);
        total_cycles += (uint32_t) (k_cycle_get_32() - start);
        result = s_flush_error;
        k_yield();
    }
    s_measuring = false;
    if (result == 0 && s_flushes != UI_FRAMES)
    {
        result = -EIO;
    }
    if (result == 0)
    {
        /* Present a persistent result without counting this extra presentation frame. */
        ui_stats(caption, dma, UI_FRAMES, UI_FRAMES, total_cycles, s_flush_cycles, true);
        lv_obj_invalidate(screen);
        lv_refr_now(display);
        result = s_flush_error;
    }
    /* Verify final framebuffer against the exact LVGL source on both paths. */
    for (uint16_t y = 0; result == 0 && y < HAL_DISPLAY_HEIGHT; y++)
    {
        result = fct_checkpoint(context);
        if (result == 0)
        {
            result = hal_display_read_row(y, s_verify, HAL_DISPLAY_WIDTH);
        }
        if (result == 0 && memcmp(s_verify, s_buffer + (size_t) y * HAL_DISPLAY_WIDTH,
            sizeof(s_verify)) != 0)
        {
            result = -EIO;
        }
    }
    if (result == 0)
    {
        uint64_t total_us = k_cyc_to_us_floor64(total_cycles);
        uint64_t flush_us = k_cyc_to_us_floor64(s_flush_cycles);
        fct_output("LVGL %s: %u frames, total=%llu us, flush=%llu us",
            dma ? "DMA2D" : "CPU", s_flushes,
            (unsigned long long) total_us, (unsigned long long) flush_us);
        fct_output("Average frame=%llu us, flush=%llu us; final pixels match",
            (unsigned long long) (total_us / UI_FRAMES),
            (unsigned long long) (flush_us / UI_FRAMES));
        uint64_t fps10 = total_us == 0U ? 0U : (uint64_t) UI_FRAMES * 10000000U / total_us;
        fct_output("Processing FPS=%llu.%llu (not panel refresh FPS)",
            (unsigned long long) (fps10 / 10U), (unsigned long long) (fps10 % 10U));
        fct_output("Observe tiles/text; fct confirm pass|fail (timing excludes this wait)");
        result = fct_wait_confirmation(context);
    }
    lv_display_delete(display);
    int cleanup = hal_display_blanking(true);
    if (result == 0)
    {
        result = cleanup;
    }
    (void) snprintf(context->reason, sizeof(context->reason), "LVGL %s flush: pixels verified, operator confirmed",
        dma ? "DMA2D" : "CPU");
    return result;
}

int fct_run_lvgl_cpu(fct_context_t *context)
{
    return ui_run(context, false);
}
int fct_run_lvgl_dma2d(fct_context_t *context)
{
    return ui_run(context, true);
}
