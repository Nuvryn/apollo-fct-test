/** @file lvgl_accel.h @brief Worker-only LVGL 9.5 native DMA2D adapter. */
#ifndef SUPPORT_LVGL_ACCEL_H
#define SUPPORT_LVGL_ACCEL_H
#include <stdbool.h>
#include <stdint.h>
int support_lvgl_accel_select(bool enabled);
void support_lvgl_accel_reset_stats(void);
int support_lvgl_accel_error(void);
uint32_t support_lvgl_accel_transfers(void);
#endif
