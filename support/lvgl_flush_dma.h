/** @file lvgl_flush_dma.h @brief Exclusive FCT-worker RGB565 IRQ flush; source held until wait. */
#ifndef SUPPORT_LVGL_FLUSH_DMA_H
#define SUPPORT_LVGL_FLUSH_DMA_H
#include <stdint.h>
int support_lvgl_flush_start(uint16_t x, uint16_t y, uint16_t width, uint16_t height,
    const uint16_t *pixels);
/* Always stops hardware and releases source ownership, including on error. */
int support_lvgl_flush_wait(void);
#endif
