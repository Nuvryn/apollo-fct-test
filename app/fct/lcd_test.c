/** @file lcd_test.c @brief Operator-confirmed panel colors and geometry test. */
#include <stdio.h>
#include "fct/fct_internal.h"
#include "hal/hal_display.h"

/* Worker-only scratch row avoids placing a full framebuffer in internal RAM. */
static uint16_t s_row[HAL_DISPLAY_WIDTH];
static const uint16_t s_colors[] = {0xf800, 0x07e0, 0x001f, 0xffff, 0x0000};

/**
 * @brief Draw one solid color, color-bar or grid pattern using a reusable RGB565 row.
 * @param[in] context Worker checkpoint context; pattern selects colors 0..4, bars 5 or grid 6.
 * @param[in] accelerated Select DMA2D fill/copy instead of CPU row writes.
 * @return 0 or the first checkpoint/display error; overwrites the framebuffer.
 */
static int fct_lcd_pattern(fct_context_t *context, unsigned int pattern, bool accelerated)
{
    if (accelerated && pattern < 5U)
    {
        int result = fct_checkpoint(context);
        return result != 0 ? result : hal_display_dma2d_fill(0, 0, HAL_DISPLAY_WIDTH, HAL_DISPLAY_HEIGHT, s_colors[pattern]);
    }
    for (uint16_t y = 0; y < HAL_DISPLAY_HEIGHT; y++)
    {
        int result = fct_checkpoint(context);
        if (result != 0)
        {
            return result;
        }
        for (uint16_t x = 0; x < HAL_DISPLAY_WIDTH; x++)
        {
            if (pattern < 5U)
            {
                s_row[x] = s_colors[pattern];
            }
            else if (pattern == 5U)
            {
                s_row[x] = s_colors[((unsigned int) x * 5U) / HAL_DISPLAY_WIDTH];
            }
            else
            {
                bool line = x % 64U == 0U || y % 60U == 0U ||
                            x == HAL_DISPLAY_WIDTH - 1U || y == HAL_DISPLAY_HEIGHT - 1U;
                s_row[x] = line ? 0xffffU : 0x0000U;
            }
        }
        result = accelerated ? hal_display_dma2d_row(y, s_row, HAL_DISPLAY_WIDTH) : hal_display_write_row(y, s_row, HAL_DISPLAY_WIDTH);
        if (result != 0)
        {
            return result;
        }
    }
    return 0;
}

/**
 * @brief Share the seven-pattern sequence and operator verdict between LCD test variants.
 * @param[in,out] context Worker case context; accelerated selects the DMA2D path.
 * @return 0 after confirmation and backlight cleanup, or a negative error.
 * @note Draws the first pattern before enabling the backlight and blanks on exit.
 */
static int fct_lcd_run(fct_context_t *context, bool accelerated)
{
    static const char *const names[] = {"red", "green", "blue", "white", "black", "color bars", "grid"};
    int result = hal_display_ready();
    if (result != 0)
    {
        return result;
    }
    result = hal_display_blanking(true);
    for (unsigned int pattern = 0; result == 0 && pattern < 7U; pattern++)
    {
        result = fct_lcd_pattern(context, pattern, accelerated);
        if (result == 0)
        {
            result = hal_display_blanking(false);
        }
        if (result == 0)
        {
            fct_output("LCD observe %s", names[pattern]);
            result = fct_sleep(context, 1200);
        }
    }
    if (result == 0)
    {
        fct_output("Check grid edges, colors and missing lines");
        result = fct_wait_confirmation(context);
    }
    int cleanup = hal_display_blanking(true);
    if (cleanup != 0)
    {
        fct_output("LCD backlight cleanup failed: %d", cleanup);
        if (result == 0)
        {
            result = cleanup;
        }
    }
    (void) snprintf(context->reason, sizeof(context->reason), "%s colors/grid confirmed by operator", accelerated ? "DMA2D LCD" : "CPU LCD");
    return result;
}

/**
 * @brief Run the operator-confirmed LCD sequence with CPU writes.
 * @param[in,out] context Worker case context for checkpoints and result text.
 * @return Status from the shared sequence; uses the display exclusively.
 */
int fct_run_lcd(fct_context_t *context)
{
    return fct_lcd_run(context, false);
}
/**
 * @brief Run the same visual sequence with DMA2D fill and row copies.
 * @param[in,out] context Worker case context for checkpoints and result text.
 * @return Status from the shared sequence; operator confirmation is still required.
 */
int fct_run_lcd_dma2d(fct_context_t *context)
{
    return fct_lcd_run(context, true);
}
