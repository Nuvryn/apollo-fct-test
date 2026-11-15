#include <stdbool.h>
struct gpio_dt_spec { int pin; };
#define DT_NODELABEL(node) 0
#define GPIO_DT_SPEC_GET(node, prop) {7}
#define GPIO_OUTPUT_ACTIVE 1
bool gpio_is_ready_dt(const struct gpio_dt_spec *spec);
int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, int flags);
int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value);
