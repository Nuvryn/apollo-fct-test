/** @file lvgl_flush_dma.h @brief Exclusive FCT-worker RGB565 IRQ flush; source held until wait. */
#ifndef SUPPORT_LVGL_FLUSH_DMA_H
#define SUPPORT_LVGL_FLUSH_DMA_H
#include <stdint.h>
/**
 * @brief Start one packed RGB565 rectangle copy into the LTDC framebuffer.
 * @param[in] x Destination column; y, width and height define the target rectangle.
 * @param[in] pixels 32-byte-aligned source in DMA-accessible memory, valid until wait ends.
 * @return 0 if started, -EBUSY if a copy is pending, or a validation/cache/device error.
 * @note Exclusive FCT worker use. Do not modify source or framebuffer during transfer;
 *       call support_lvgl_flush_wait() after every successful start before reusing buffers.
 */
int support_lvgl_flush_start(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
    const uint16_t *pixels);
/**
 * @brief Wait for DMA completion, stop hardware and invalidate destination cache lines.
 * @return 0 on success, -EALREADY if no copy is pending, or a DMA/timeout/cache error.
 * @note No parameters. Exclusive worker use; releases source ownership even on
 *       error, so callers can safely tell LVGL its draw buffer is available again.
 */
int support_lvgl_flush_wait(void);
#endif
