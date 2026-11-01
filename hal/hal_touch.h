/** @file hal_touch.h @brief Worker-owned capacitive touch; first contact pointer only. */
#ifndef HAL_TOUCH_H
#define HAL_TOUCH_H
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    char controller[12];
    uint16_t version;
    /* Native controller coordinate counts before orientation/scaling. */
    uint16_t raw_width, raw_height;
    uint16_t runtime_width, runtime_height;
    uint16_t config_width, config_height;
    int config_error;
    bool range_from_runtime;
    uint8_t address;
    bool swap_xy;
} hal_touch_info_t;
typedef struct {
    bool pressed;
    uint8_t contacts;
    uint16_t x, y;
} hal_touch_sample_t;
/* Resets and identifies controller; never updates controller nonvolatile config. */
int hal_touch_init(hal_touch_info_t *info);
int hal_touch_read(hal_touch_sample_t *sample);
#endif
