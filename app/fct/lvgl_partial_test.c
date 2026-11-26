/** @file lvgl_partial_test.c @brief Dirty-region CPU/IRQ-DMA comparison with background load. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <lvgl.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include "fct/fct_internal.h"
#include "hal/hal_display.h"
#include "support/lvgl_accel.h"
#include "support/lvgl_flush_dma.h"

BUILD_ASSERT(LV_DRAW_BUF_STRIDE_ALIGN == 1, "Partial adapter expects packed RGB565 rows");

#define PARTIAL_FRAMES 300U
#define BUFFER_PIXELS (HAL_DISPLAY_WIDTH * 40U)
#define BG_PERIOD_MS 20U
static uint16_t s_buffers[2][BUFFER_PIXELS] __attribute__((section("SDRAM1"), aligned(32)));
static struct k_thread s_bg_thread;
K_THREAD_STACK_DEFINE(s_bg_stack, 1024);
K_SEM_DEFINE(s_bg_ready, 0, 1);
static atomic_t s_bg_running;
static int64_t s_bg_due;
static uint32_t s_bg_samples, s_bg_missed, s_bg_max_late_ms;
static bool s_dma, s_pending, s_validate, s_count;
static int s_error;
static lv_area_t s_area;
static const uint16_t *s_source;
static uint64_t s_bytes, s_wait_cycles;
static uint32_t s_chunks;

/**
 * @brief Measure scheduling lateness against absolute 20ms deadlines during rendering.
 * @param[in] a Unused thread argument; b and c are also unused.
 * @note No return value. Runs in the probe thread, signals initial readiness and
 *       exits when s_bg_running clears. The worker reads statistics only after join.
 */
static void background(void *a, void *b, void *c)
{
    (void) a;
    (void) b;
    (void) c;
    int64_t due = k_uptime_get() + BG_PERIOD_MS;
    s_bg_due = due;
    k_sem_give(&s_bg_ready);
    while (atomic_get(&s_bg_running) != 0)
    {
        k_sleep(K_TIMEOUT_ABS_MS(due));
        if (atomic_get(&s_bg_running) == 0)
        {
            break;
        }
        int64_t now = k_uptime_get();
        uint32_t late = now > due ? (uint32_t) (now - due) : 0U;
        s_bg_samples++;
        s_bg_missed += late / BG_PERIOD_MS;
        if (late > s_bg_max_late_ms)
        {
            s_bg_max_late_ms = late;
        }
        due += (int64_t) (late / BG_PERIOD_MS + 1U) * BG_PERIOD_MS;
        s_bg_due = due;
    }
}

/**
 * @brief Compare one destination rectangle against packed source rows before source reuse.
 * @param[in] area Screen rectangle; source holds its RGB565 pixels.
 * @return 0 for identical rows, -ENODEV without a framebuffer, or -EIO for mismatch.
 * @note Worker only, after copy completion and any required cache invalidation.
 */
static int verify_chunk(const lv_area_t *area, const uint16_t *source)
{
    uint16_t *frame = display_get_framebuffer(DEVICE_DT_GET(DT_NODELABEL(ltdc)));
    if (frame == NULL)
    {
        return -ENODEV;
    }
    size_t width = (size_t) lv_area_get_width(area);
    for (int32_t y = area->y1; y <= area->y2; y++)
    {
        const uint16_t *row = frame + (size_t) y * HAL_DISPLAY_WIDTH + area->x1;
        if (memcmp(row, source, width * sizeof(*source)) != 0)
        {
            return -EIO;
        }
        source += width;
    }
    return 0;
}

/**
 * @brief Finish a pending DMA flush, optionally verify pixels and release LVGL's buffer.
 * @param[in] display LVGL instance owning the pending source.
 * @note No return value. Worker-only wait callback; errors are latched in s_error.
 *       Without a pending flush this is a no-op, allowing unconditional cleanup calls.
 */
static void partial_wait(lv_display_t *display)
{
    if (!s_pending)
    {
        return;
    }
    uint32_t start = k_cycle_get_32();
    int result = support_lvgl_flush_wait();
    if (s_count)
    {
        s_wait_cycles += (uint32_t) (k_cycle_get_32() - start);
    }
    s_pending = false;
    if (result == 0 && s_validate)
    {
        result = verify_chunk(&s_area, s_source);
    }
    if (result != 0 && s_error == 0)
    {
        s_error = result;
    }
    /* Only worker context touches LVGL; ISR merely releases a semaphore. */
    lv_display_flush_ready(display);
}

/**
 * @brief Flush a dirty region synchronously on CPU or start an asynchronous DMA copy.
 * @param[in] display LVGL instance; area and pixels describe packed RGB565 rows.
 * @note No return value. Worker callback; successful DMA start retains the source
 *       until partial_wait(), while CPU copying releases it before return.
 */
static void partial_flush(lv_display_t *display, const lv_area_t *area, uint8_t *pixels)
{
    int result = s_error;
    uint16_t width = (uint16_t) lv_area_get_width(area);
    uint16_t height = (uint16_t) lv_area_get_height(area);
    if (s_count)
    {
        s_bytes += (uint64_t) width * height * sizeof(uint16_t);
        s_chunks++;
    }
    if (result == 0 && s_dma)
    {
        s_area = *area;
        s_source = (const uint16_t *) pixels;
        result = support_lvgl_flush_start((uint16_t) area->x1, (uint16_t) area->y1,
            width, height, s_source);
        if (result == 0)
        {
            s_pending = true;
            return;
        }
    }
    else if (result == 0)
    {
        struct display_buffer_descriptor desc = {
            .buf_size = (size_t) width * height * sizeof(uint16_t),
            .width = width,
            .height = height,
            .pitch = width};
        result = display_write(DEVICE_DT_GET(DT_NODELABEL(ltdc)),
            (uint16_t) area->x1, (uint16_t) area->y1, &desc, pixels);
        if (result == 0 && s_validate)
        {
            result = verify_chunk(area, (const uint16_t *) pixels);
        }
    }
    if (result != 0 && s_error == 0)
    {
        s_error = result;
    }
    lv_display_flush_ready(display);
}

/**
 * @brief Compare dirty-region copying while measuring a separate thread's scheduling latency.
 * @param[in,out] context Worker case context; dma selects IRQ DMA2D or CPU copying.
 * @return 0 after verification, operator verdict and cleanup, or a negative error.
 * @note Excludes warm-up from measurement; drains pending DMA and joins the probe
 *       before deleting display state or reading shared latency counters.
 */
static int partial_run(fct_context_t *context, bool dma)
{
    int result = hal_display_ready();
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
    lv_display_set_buffers(display, s_buffers[0], s_buffers[1], sizeof(s_buffers[0]),
        LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(display, partial_flush);
    lv_display_set_flush_wait_cb(display, partial_wait);
    s_dma = dma;
    s_pending = false;
    s_validate = false;
    s_count = false;
    s_error = 0;
    lv_obj_t *screen = lv_display_get_screen_active(display);
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x102030), 0);
    lv_obj_t *title = lv_label_create(screen);
    lv_obj_set_style_text_color(title, lv_color_white(), 0);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_label_set_text(title, dma ? "PARTIAL / IRQ DMA2D / double buffer" : "PARTIAL / CPU copy / double buffer");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t *tile = lv_obj_create(screen);
    lv_obj_set_size(tile, 96, 64);
    lv_obj_set_style_bg_color(tile, lv_color_hex(0x40c080), 0);
    lv_obj_set_style_border_width(tile, 0, 0);
    lv_obj_set_pos(tile, 80, 180);
    lv_obj_t *caption = lv_label_create(screen);
    lv_obj_set_style_text_color(caption, lv_color_white(), 0);
    lv_obj_set_style_text_font(caption, &lv_font_montserrat_20, 0);
    lv_obj_set_width(caption, HAL_DISPLAY_WIDTH - 32);
    lv_obj_align(caption, LV_ALIGN_BOTTOM_MID, 0, -24);
    lv_label_set_text(caption, "Frame 0/300; only changed regions are refreshed");
    /* Initial full-screen paint is warm-up and excluded in BOTH modes. */
    lv_refr_now(display);
    partial_wait(display);
    result = s_error;
    if (result == 0)
    {
        result = hal_display_blanking(false);
    }
    s_bytes = 0;
    s_wait_cycles = 0;
    s_chunks = 0;
    s_bg_samples = 0;
    s_bg_missed = 0;
    s_bg_max_late_ms = 0;
    bool bg_started = false;
    k_thread_runtime_stats_t cpu_before = {0}, cpu_after = {0};
    k_thread_runtime_stats_t ui_before = {0}, ui_after = {0};
    uint64_t wall_start = 0, wall_us = 0;
    if (result == 0)
    {
        k_sem_reset(&s_bg_ready);
        atomic_set(&s_bg_running, 1);
        k_thread_create(&s_bg_thread, s_bg_stack, K_THREAD_STACK_SIZEOF(s_bg_stack),
            background, NULL, NULL, NULL, 18, 0, K_NO_WAIT);
        bg_started = true;
        k_sem_take(&s_bg_ready, K_FOREVER);
        (void) k_thread_runtime_stats_all_get(&cpu_before);
        (void) k_thread_runtime_stats_get(k_current_get(), &ui_before);
        wall_start = (uint64_t) k_uptime_ticks();
        s_count = true;
    }
    unsigned int completed = 0;
    for (unsigned int frame = 0; result == 0 && frame < PARTIAL_FRAMES; frame++)
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            break;
        }
        lv_obj_set_pos(tile, 80 + (int) (frame % 120U) * 4, 180);
        /* Updating the label every 30 frames avoids making it the workload. */
        if (frame % 30U == 0U)
        {
            lv_label_set_text_fmt(caption, "Frame %u/300; only changed regions are refreshed", frame + 1U);
        }
        lv_refr_now(display);
        partial_wait(display); /* Include final DMA completion in each update's wall time. */
        result = s_error;
        completed++;
    }
    s_count = false;
    if (bg_started)
    {
        wall_us = k_ticks_to_us_floor64((uint64_t) k_uptime_ticks() - wall_start);
        (void) k_thread_runtime_stats_get(k_current_get(), &ui_after);
        (void) k_thread_runtime_stats_all_get(&cpu_after);
        int64_t stopped_at = k_uptime_get();
        atomic_set(&s_bg_running, 0);
        k_wakeup(&s_bg_thread);
        (void) k_thread_join(&s_bg_thread, K_FOREVER);
        /* Read shared probe fields only after join; include never-served deadlines. */
        if (stopped_at >= s_bg_due)
        {
            uint32_t late = (uint32_t) (stopped_at - s_bg_due);
            s_bg_missed += late / BG_PERIOD_MS + 1U;
            if (late > s_bg_max_late_ms)
            {
                s_bg_max_late_ms = late;
            }
        }
    }
    if (result == 0)
    {
        uint64_t execution = cpu_after.execution_cycles - cpu_before.execution_cycles;
        uint64_t busy = cpu_after.total_cycles - cpu_before.total_cycles;
        uint64_t idle10 = execution == 0U || busy > execution ? 0U : (execution - busy) * 1000U / execution;
        uint64_t fps10 = wall_us == 0U ? 0U : (uint64_t) completed * 10000000U / wall_us;
        uint64_t ui_us = k_cyc_to_us_floor64(ui_after.execution_cycles - ui_before.execution_cycles);
        uint64_t wait_us = k_cyc_to_us_floor64(s_wait_cycles);
        fct_output("PARTIAL %s: updates=%u FPS=%llu.%llu wall=%llu us UI-thread=%llu us",
            dma ? "IRQ-DMA2D" : "CPU", completed, (unsigned long long) (fps10 / 10U),
            (unsigned long long) (fps10 % 10U), (unsigned long long) wall_us, (unsigned long long) ui_us);
        fct_output("Flush chunks=%u bytes=%llu; blocked-wait=%llu us; CPU idle=%llu.%llu%%",
            s_chunks, (unsigned long long) s_bytes, (unsigned long long) wait_us,
            (unsigned long long) (idle10 / 10U), (unsigned long long) (idle10 % 10U));
        fct_output("BG prio18 period20ms: samples=%u missed-periods=%u max-late=%u ms",
            s_bg_samples, s_bg_missed, s_bg_max_late_ms);
        lv_label_set_text_fmt(caption,
            "DONE %u/300 | processing FPS %llu.%llu | idle %llu.%llu%%\nBG samples %u / missed %u / max-late %u ms",
            completed, (unsigned long long) (fps10 / 10U), (unsigned long long) (fps10 % 10U),
            (unsigned long long) (idle10 / 10U), (unsigned long long) (idle10 % 10U),
            s_bg_samples, s_bg_missed, s_bg_max_late_ms);
        /* Untimed full repaint verifies all flushed rectangles before source reuse. */
        s_validate = true;
        lv_obj_invalidate(screen);
        lv_refr_now(display);
        partial_wait(display);
        result = s_error;
        if (result == 0)
        {
            fct_output("All validation rectangles match; observe screen then fct confirm pass|fail");
            result = fct_wait_confirmation(context);
        }
    }
    partial_wait(display);
    lv_display_delete(display);
    int cleanup = hal_display_blanking(true);
    if (result == 0)
    {
        result = cleanup;
    }
    (void) snprintf(context->reason, sizeof(context->reason), "PARTIAL %s: rectangle pixels verified, operator confirmed",
        dma ? "IRQ DMA2D" : "CPU");
    return result;
}
/**
 * @brief Select CPU copying for the worker's partial-refresh comparison.
 * @param[in,out] context Case context; returns the shared partial-run status.
 */
int fct_run_lvgl_partial_cpu(fct_context_t *context)
{
    return partial_run(context, false);
}
/**
 * @brief Select interrupt-driven DMA2D copying for the partial-refresh comparison.
 * @param[in,out] context Case context; returns the shared partial-run status.
 */
int fct_run_lvgl_partial_dma2d(fct_context_t *context)
{
    return partial_run(context, true);
}
