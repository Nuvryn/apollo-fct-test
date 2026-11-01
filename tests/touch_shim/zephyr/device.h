#ifndef TOUCH_TEST_DEVICE_H
#define TOUCH_TEST_DEVICE_H
#include <stdbool.h>
struct device { int unused; };
extern const struct device test_display;
#define DT_NODELABEL(node) 0
#define DEVICE_DT_GET(node) (&test_display)
bool device_is_ready(const struct device *device);
#endif
