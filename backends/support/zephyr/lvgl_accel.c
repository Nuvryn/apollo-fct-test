/** @file lvgl_accel.c @brief Native LVGL DMA2D selection and bounded synchronous transfers. */
#include <errno.h>
#include <string.h>
#include <zephyr/cache.h>
#include <zephyr/kernel.h>
#include <soc.h>
#include <lvgl.h>
#include <core/lv_global.h>
#include <draw/dma2d/lv_draw_dma2d_private.h>
#include "support/lvgl_accel.h"

static lv_draw_unit_t *s_unit;
static int32_t (*s_evaluate)(lv_draw_unit_t *, lv_draw_task_t *);
static bool s_enabled;
static int s_error;
static uint32_t s_transfers;

static int32_t accel_evaluate(lv_draw_unit_t *unit, lv_draw_task_t *task)
{
    return s_enabled && s_error == 0 ? s_evaluate(unit, task) : 0;
}

int support_lvgl_accel_select(bool enabled)
{
    if (s_unit == NULL)
    {
        for (lv_draw_unit_t *unit = LV_GLOBAL_DEFAULT()->draw_info.unit_head; unit != NULL; unit = unit->next)
        {
            if (unit->name != NULL && strcmp(unit->name, "DMA2D") == 0)
            {
                s_unit = unit;
                s_evaluate = unit->evaluate_cb;
                unit->evaluate_cb = accel_evaluate;
                break;
            }
        }
    }
    /* LVGL enables the NVIC even in polling mode; this adapter never uses IRQs. */
    NVIC_DisableIRQ(DMA2D_IRQn);
    s_enabled = enabled;
    return s_unit == NULL ? -ENODEV : 0;
}
void support_lvgl_accel_reset_stats(void)
{
    s_error = 0;
    s_transfers = 0;
}
int support_lvgl_accel_error(void) { return s_error; }
uint32_t support_lvgl_accel_transfers(void) { return s_transfers; }

/* Linker wrapper keeps external LVGL sources unchanged. The native backend has
 * no timeout; waiting here bounds each transfer before it returns to dispatch.
 */
void __real_lv_draw_dma2d_configure_and_start_transfer(const lv_draw_dma2d_configuration_t *conf);
void __wrap_lv_draw_dma2d_configure_and_start_transfer(const lv_draw_dma2d_configuration_t *conf)
{
    __HAL_RCC_DMA2D_CLK_ENABLE();
    __HAL_RCC_DMA2D_FORCE_RESET();
    __HAL_RCC_DMA2D_RELEASE_RESET();
    /* Preserve dirty edge pixels before native post-transfer invalidation.
     * Match its stride*height span including the final-row tail. The demo
     * reserves a guard scanline after its draw buffer for this native behavior.
     */
    size_t bpp = conf->output_cf == LV_DRAW_DMA2D_OUTPUT_CF_RGB565 ? 2U : 4U;
    uintptr_t first = (uintptr_t) conf->output_address & ~(uintptr_t) 31U;
    uintptr_t last = ((uintptr_t) conf->output_address +
        (size_t) (conf->w + conf->output_offset) * bpp * conf->h + 31U) & ~(uintptr_t) 31U;
    int result = sys_cache_data_flush_and_invd_range((void *) first, last - first);
    if (result == 0 && s_error == 0)
    {
        __real_lv_draw_dma2d_configure_and_start_transfer(conf);
        s_transfers++;
        int64_t started = k_uptime_get();
        while ((DMA2D->CR & DMA2D_CR_START) != 0U)
        {
            if ((DMA2D->ISR & (DMA2D_ISR_TEIF | DMA2D_ISR_CEIF)) != 0U)
            {
                result = -EIO;
                break;
            }
            if (k_uptime_get() - started >= 100)
            {
                result = -ETIMEDOUT;
                break;
            }
            k_busy_wait(1);
        }
        if ((DMA2D->ISR & (DMA2D_ISR_TEIF | DMA2D_ISR_CEIF)) != 0U)
        {
            result = -EIO;
        }
    }
    if (result != 0)
    {
        s_error = result;
    }
    __HAL_RCC_DMA2D_FORCE_RESET();
    __HAL_RCC_DMA2D_RELEASE_RESET();
    __DSB();
}
