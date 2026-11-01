/** @file hal_touch.c @brief Touch skeleton; no hardware access. */
#include <errno.h>
#include "hal/hal_touch.h"
int hal_touch_init(hal_touch_info_t *info) { (void) info; return -ENOSYS; }
int hal_touch_read(hal_touch_sample_t *sample) { (void) sample; return -ENOSYS; }
