#include <stdbool.h>
#include <zephyr/device.h>
struct gpio_dt_spec { const struct device *port; unsigned int pin; };
#define TEST_reset_gpios {&test_display, 8}
#define TEST_int_gpios {&test_display, 7}
#define GPIO_DT_SPEC_GET(node, prop) TEST_##prop
#define GPIO_INPUT 1U
#define GPIO_PULL_UP 2U
#define GPIO_OUTPUT_ACTIVE 4U
bool gpio_is_ready_dt(const struct gpio_dt_spec *spec);
int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, unsigned int flags);
int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value);
