/** @file lvgl_flush_dma.c @brief Interrupt-driven DMA2D partial RGB565 copy. */
#include <errno.h>
#include <zephyr/cache.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <soc.h>
#include "hal/hal_display.h"
#include "support/lvgl_flush_dma.h"

K_SEM_DEFINE(s_done, 0, 1);
static bool s_connected;
static bool s_pending;
static volatile int s_irq_result;
static uint16_t *s_target;
static uint16_t s_width, s_height;

/**
 * @brief Acknowledge DMA2D completion/error and wake the waiting worker.
 * @param[in] arg Unused IRQ argument.
 * @note No return value. ISR context only: records status and signals a semaphore;
 *       cache maintenance and LVGL completion run later in worker context.
 */
static void flush_irq(const void *arg)
{
    (void) arg;
    uint32_t flags = DMA2D->ISR;
    uint32_t relevant = DMA2D_ISR_TCIF | DMA2D_ISR_TEIF | DMA2D_ISR_CEIF;
    if ((flags & relevant) == 0U)
    {
        return;
    }
    DMA2D->CR &= ~(DMA2D_CR_TCIE | DMA2D_CR_TEIE | DMA2D_CR_CEIE);
    DMA2D->IFCR = relevant;
    s_irq_result = (flags & (DMA2D_ISR_TEIF | DMA2D_ISR_CEIF)) != 0U ? -EIO : 0;
    k_sem_give(&s_done);
}

/* Expand each destination row to cache-line boundaries. Clean before DMA to
 * preserve adjacent dirty pixels, and invalidate after DMA so CPU readback sees
 * the new pixels. The CPU must leave the framebuffer untouched until wait ends.
 */
static int target_cache(bool prepare)
{
    for (uint16_t row = 0; row < s_height; row++)
    {
        uintptr_t address = (uintptr_t) (s_target + (size_t) row * HAL_DISPLAY_WIDTH);
        uintptr_t first = address & ~(uintptr_t) 31U;
        uintptr_t last = (address + s_width * sizeof(uint16_t) + 31U) & ~(uintptr_t) 31U;
        int result = prepare ? sys_cache_data_flush_and_invd_range((void *) first, last - first) :
            sys_cache_data_invd_range((void *) first, last - first);
        if (result != 0)
        {
            return result;
        }
    }
    return 0;
}

/**
 * @brief Prepare cache ownership and program one interrupt-driven RGB565 rectangle copy.
 * @param[in] x Destination column; y, width and height define the rectangle.
 * @param[in] pixels Aligned packed source, retained until support_lvgl_flush_wait() finishes.
 * @return 0 if DMA starts, or a busy, bounds, readiness or cache error.
 * @note Exclusive worker use; this adapter resets DMA2D and cannot share an active engine.
 */
int support_lvgl_flush_start(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
    const uint16_t *pixels)
{
    if (s_pending)
    {
        return -EBUSY;
    }
    if (pixels == NULL || ((uintptr_t) pixels & 31U) != 0U || width == 0U || height == 0U ||
        x >= HAL_DISPLAY_WIDTH || y >= HAL_DISPLAY_HEIGHT ||
        width > HAL_DISPLAY_WIDTH - x || height > HAL_DISPLAY_HEIGHT - y)
    {
        return -EINVAL;
    }
    int result = hal_display_ready();
    if (result != 0)
    {
        return result;
    }
    uint16_t *frame = display_get_framebuffer(DEVICE_DT_GET(DT_NODELABEL(ltdc)));
    if (frame == NULL)
    {
        return -ENODEV;
    }
    if (!s_connected)
    {
        IRQ_CONNECT(DMA2D_IRQn, 5, flush_irq, NULL, 0);
        s_connected = true;
    }
    s_target = frame + (size_t) y * HAL_DISPLAY_WIDTH + x;
    s_width = width;
    s_height = height;
    size_t bytes = (size_t) width * height * sizeof(uint16_t);
    result = sys_cache_data_flush_range((void *) pixels, (bytes + 31U) & ~(size_t) 31U);
    if (result == 0)
    {
        result = target_cache(true);
    }
    if (result != 0)
    {
        return result;
    }
    irq_disable(DMA2D_IRQn);
    __HAL_RCC_DMA2D_CLK_ENABLE();
    __HAL_RCC_DMA2D_FORCE_RESET();
    __HAL_RCC_DMA2D_RELEASE_RESET();
    NVIC_ClearPendingIRQ(DMA2D_IRQn);
    k_sem_reset(&s_done);
    s_irq_result = -EIO;
    s_pending = true;
    DMA2D->OPFCCR = 2U;
    DMA2D->FGPFCCR = 2U;
    /* The source rectangle is packed. The destination advances by one full LCD row. */
    DMA2D->FGMAR = (uint32_t) (uintptr_t) pixels;
    DMA2D->FGOR = 0;
    DMA2D->OMAR = (uint32_t) (uintptr_t) s_target;
    DMA2D->OOR = HAL_DISPLAY_WIDTH - width;
    DMA2D->NLR = ((uint32_t) width << DMA2D_NLR_PL_Pos) | height;
    __DSB();
    irq_enable(DMA2D_IRQn);
    DMA2D->CR = DMA2D_CR_TCIE | DMA2D_CR_TEIE | DMA2D_CR_CEIE | DMA2D_CR_START;
    return 0;
}

/**
 * @brief Wait up to 100ms, stop/reset DMA2D and restore CPU visibility of destination pixels.
 * @return 0 or a pending-state, timeout, DMA or cache error.
 * @note No parameters. Exclusive worker use; hardware is stopped before source
 *       reuse even on timeout. The caller remains responsible for notifying LVGL.
 */
int support_lvgl_flush_wait(void)
{
    if (!s_pending)
    {
        return -EALREADY;
    }
    int result = k_sem_take(&s_done, K_MSEC(100));
    result = result == 0 ? s_irq_result : -ETIMEDOUT;
    /* Quiesce DMA even on timeout before releasing the buffers to the caller. */
    irq_disable(DMA2D_IRQn);
    __HAL_RCC_DMA2D_FORCE_RESET();
    __HAL_RCC_DMA2D_RELEASE_RESET();
    NVIC_ClearPendingIRQ(DMA2D_IRQn);
    __DSB();
    s_pending = false;
    int cache_result = target_cache(false);
    return result != 0 ? result : cache_result;
}
