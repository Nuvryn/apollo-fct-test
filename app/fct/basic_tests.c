/** @file basic_tests.c @brief Basic board tests using HAL and OSAL only. */
#include <errno.h>
#include <stdio.h>
#include "fct/fct_internal.h"
#include "hal/hal_dev.h"
#include "hal/hal_gpio.h"
#include "osal/osal.h"
#include "support/test_fixture.h"
#include "support/network_stack.h"
#include "support/tls_stack.h"

/**
 * @brief Translate logical LED on/off into the fixture's raw GPIO polarity.
 * @param[in] pin Fixture wiring; on selects the desired logical LED state.
 * @return 0 on success, -ENODEV without a port, or a GPIO write error.
 * @note Worker only; the output pin must already be configured.
 */
static int fct_led_level(const support_test_pin_t *pin, bool on)
{
    hal_gpio_port_t port = hal_gpio_get_port(pin->port_name);
    return port == NULL ? -ENODEV : hal_gpio_write(port, pin->pin, on != pin->active_low);
}

/**
 * @brief Flash each fixture LED three times and ask the operator to confirm visibility.
 * @param[in,out] context Worker case context for cancellation and result text.
 * @return 0 after confirmation, or an initialization, wait, verdict or cleanup error.
 * @note Turns off every configured LED on exit, including failure and cancellation.
 */
int fct_run_led(fct_context_t *context)
{
    size_t count;
    size_t configured = 0;
    int result = 0;
    const support_test_pin_t *leds = support_test_leds(&count);
    for (size_t idx = 0; idx < count; idx++)
    {
        hal_gpio_port_t port = hal_gpio_get_port(leds[idx].port_name);
        result = port == NULL ? -ENODEV : hal_gpio_init(port, leds[idx].pin, HAL_GPIO_MODE_OUT_PP);
        if (result != 0)
        {
            break;
        }
        configured++;
        result = fct_led_level(&leds[idx], false);
        if (result != 0)
        {
            break;
        }
    }
    for (size_t idx = 0; result == 0 && idx < count; idx++)
    {
        fct_output("Observe %s: three flashes", leds[idx].name);
        for (unsigned int pulse = 0; result == 0 && pulse < 3U; pulse++)
        {
            result = fct_led_level(&leds[idx], true);
            if (result == 0)
            {
                result = fct_sleep(context, 250);
            }
            if (result == 0)
            {
                result = fct_led_level(&leds[idx], false);
            }
            if (result == 0)
            {
                result = fct_sleep(context, 250);
            }
        }
    }
    if (result == 0)
    {
        result = fct_wait_confirmation(context);
    }
    for (size_t idx = 0; idx < configured; idx++)
    {
        int cleanup = fct_led_level(&leds[idx], false);
        if (cleanup != 0)
        {
            fct_output("LED cleanup failed: %s error %d", leds[idx].name, cleanup);
            if (result == 0)
            {
                result = cleanup;
            }
        }
    }
    (void) snprintf(context->reason, sizeof(context->reason), "LED sequence confirmed by operator");
    return result;
}

/**
 * @brief Debounce a key transition by requiring four consecutive matching samples.
 * @param[in] context Deadline/cancel context; port and pin identify the input.
 * @param[in] wanted Raw level to observe, sampled at 10ms intervals.
 * @return 0 after a stable transition, or a read, cancellation or deadline error.
 * @note Blocks only the worker and relies on the case deadline to bound the wait.
 */
static int fct_wait_level(const fct_context_t *context, hal_gpio_port_t port,
    uint8_t pin, int wanted)
{
    unsigned int stable = 0;
    do
    {
        int result = fct_sleep(context, 10);
        int level;
        if (result != 0)
        {
            return result;
        }
        level = hal_gpio_read(port, pin);
        if (level < 0)
        {
            return level;
        }
        stable = level == wanted ? stable + 1U : 0U;
    } while (stable < 4U);
    return 0;
}

/**
 * @brief Learn released raw levels, then require a press/release cycle on all four keys.
 * @param[in,out] context Worker case context for deadline checks and result text.
 * @return 0 after all cycles, or a fixture, GPIO, unstable-baseline or wait error.
 * @note The operator must release every key before baseline sampling; polarity
 *       is learned from the board rather than assumed from a key name.
 */
int fct_run_keys(fct_context_t *context)
{
    size_t count;
    const support_test_pin_t *keys = support_test_keys(&count);
    hal_gpio_port_t ports[4];
    int baseline[4];
    int result;
    if (count != 4U)
    {
        return -EINVAL;
    }
    fct_output("Release all four keys; sampling idle levels in 1 second");
    result = fct_sleep(context, 1000);
    if (result != 0)
    {
        return result;
    }
    for (size_t idx = 0; idx < count; idx++)
    {
        ports[idx] = hal_gpio_get_port(keys[idx].port_name);
        result = ports[idx] == NULL ? -ENODEV : hal_gpio_init(ports[idx], keys[idx].pin, keys[idx].input_mode);
        if (result != 0)
        {
            return result;
        }
        baseline[idx] = hal_gpio_read(ports[idx], keys[idx].pin);
        if (baseline[idx] < 0)
        {
            return baseline[idx];
        }
        for (unsigned int sample = 0; sample < 10U; sample++)
        {
            result = fct_sleep(context, 10);
            if (result != 0)
            {
                return result;
            }
            result = hal_gpio_read(ports[idx], keys[idx].pin);
            if (result < 0)
            {
                return result;
            }
            if (result != baseline[idx])
            {
                return -EIO;
            }
        }
        fct_output("%s idle raw=%d", keys[idx].name, baseline[idx]);
    }
    for (size_t idx = 0; idx < count; idx++)
    {
        fct_output("Press then release %s", keys[idx].name);
        result = fct_wait_level(context, ports[idx], keys[idx].pin, !baseline[idx]);
        if (result == 0)
        {
            result = fct_wait_level(context, ports[idx], keys[idx].pin, baseline[idx]);
        }
        if (result != 0)
        {
            fct_output("Incomplete key: %s", keys[idx].name);
            return result;
        }
        fct_output("%s completed", keys[idx].name);
    }
    (void) snprintf(context->reason, sizeof(context->reason), "four press/release cycles detected");
    return 0;
}

/**
 * @brief Check that GPIO controllers referenced by the LED/key fixture are available.
 * @param[out] context Worker case context receiving the success explanation.
 * @return 0 if every controller resolves, or -ENODEV; does not drive or sample pins.
 */
int fct_run_gpio(fct_context_t *context)
{
    size_t count;
    const support_test_pin_t *pins = support_test_leds(&count);
    for (size_t idx = 0; idx < count; idx++)
    {
        if (hal_gpio_get_port(pins[idx].port_name) == NULL)
        {
            return -ENODEV;
        }
    }
    pins = support_test_keys(&count);
    for (size_t idx = 0; idx < count; idx++)
    {
        if (hal_gpio_get_port(pins[idx].port_name) == NULL)
        {
            return -ENODEV;
        }
    }
    (void) snprintf(context->reason, sizeof(context->reason), "GPIO controllers ready; electrical behavior untested");
    return 0;
}

/**
 * @brief Check I2C2 controller readiness without communicating with attached devices.
 * @param[out] context Worker case context receiving the limited success claim.
 * @return 0 for an available bus, or -ENODEV; no address scan or data write is performed.
 */
int fct_run_i2c(fct_context_t *context)
{
    if (hal_i2c_get_bus(support_test_i2c_name()) == NULL)
    {
        return -ENODEV;
    }
    (void) snprintf(context->reason, sizeof(context->reason), "I2C2 controller ready; devices and bus signals untested");
    return 0;
}

/**
 * @brief Exercise real lwIP UDP/IPv4 software loopback with a one-second wait limit.
 * @param[in,out] context Worker case context for a checkpoint and result text.
 * @return 0 for matching loopback data, or a checkpoint/stack error.
 * @note This test does not exercise the Ethernet MAC, PHY or cable.
 */
int fct_run_lwip(fct_context_t *context)
{
    int result = fct_checkpoint(context);
    if (result == 0)
    {
        result = support_network_selftest(1000);
    }
    (void) snprintf(context->reason, sizeof(context->reason),
        "lwIP UDP/IPv4 127.0.0.1 payload verified; MAC/PHY/cable untested");
    return result;
}

/**
 * @brief Check Mbed TLS hashing, PSA RNG and client setup without opening a connection.
 * @param[in,out] context Worker case context for a checkpoint and result text.
 * @return 0 on self-test success, or a checkpoint/TLS backend error.
 * @note No TLS handshake or remote certificate verification is performed.
 */
int fct_run_tls(fct_context_t *context)
{
    int result = fct_checkpoint(context);
    if (result == 0)
    {
        result = support_tls_selftest();
    }
    (void) snprintf(context->reason, sizeof(context->reason), "Native Mbed TLS SHA256/PSA RNG/client setup; no handshake");
    return result;
}
