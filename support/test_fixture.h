/** @file test_fixture.h @brief Pure-value board wiring for functional tests. */
#ifndef SUPPORT_TEST_FIXTURE_H
#define SUPPORT_TEST_FIXTURE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "hal/hal_gpio.h"

typedef struct
{
    const char *name;
    const char *port_name;
    uint8_t pin;
    bool active_low;
    hal_gpio_mode_t input_mode;
} support_test_pin_t;

/**
 * @brief Get static LED wiring values without exposing Zephyr devicetree types.
 * @param[out] count Non-NULL storage for the number of entries.
 * @return Read-only fixture array with static lifetime; never free it.
 */
const support_test_pin_t *support_test_leds(size_t *count);
/**
 * @brief Get key wiring in the order used by the press/release test.
 * @param[out] count Non-NULL storage for the number of entries.
 * @return Read-only fixture array with static lifetime; no hardware access.
 */
const support_test_pin_t *support_test_keys(size_t *count);
/**
 * @brief Get the fixture's I2C controller name for HAL lookup.
 * @return Static name string; no parameters or device readiness guarantee.
 */
const char *support_test_i2c_name(void);
/**
 * @brief Get the fixture's CAN controller name for HAL lookup.
 * @return Static name string; no parameters or device readiness guarantee.
 */
const char *support_test_can_name(void);

#endif
