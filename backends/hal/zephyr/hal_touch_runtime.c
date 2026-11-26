/** @file hal_touch_runtime.c @brief Apollo RGB connector FT/GT touch over independent GPIO-I2C. */
#include <errno.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>
#include "hal/hal_touch.h"
#include "hal/hal_display.h"

static const struct device *const s_bus = DEVICE_DT_GET(DT_NODELABEL(fct_touch_i2c));
static const struct gpio_dt_spec s_reset = GPIO_DT_SPEC_GET(DT_NODELABEL(fct_touch), reset_gpios);
static const struct gpio_dt_spec s_int = GPIO_DT_SPEC_GET(DT_NODELABEL(fct_touch), int_gpios);
static hal_touch_info_t s_info;
static hal_touch_sample_t s_last;
static bool s_ready, s_gt;

/**
 * @brief Read the selected controller using its FT 8-bit or GT 16-bit register address.
 * @param[in] reg Register index; data receives count bytes synchronously.
 * @return Native I2C status; uses s_info.address and s_gt set during identification.
 */
static int touch_read_reg(uint16_t reg, uint8_t *data, size_t count)
{
    uint8_t address[2] = {(uint8_t) (reg >> 8), (uint8_t) reg};
    return i2c_write_read(s_bus, s_info.address, s_gt ? address : address + 1,
        s_gt ? 2 : 1, data, count);
}
/**
 * @brief Write one mode/status byte using the selected controller's address width.
 * @param[in] reg Register index; value is the byte to write.
 * @return Native I2C status; synchronous and restricted to the owning worker.
 */
static int touch_write_reg(uint16_t reg, uint8_t value)
{
    uint8_t data[3] = {(uint8_t) (reg >> 8), (uint8_t) reg, value};
    return i2c_write(s_bus, s_gt ? data : data + 1, s_gt ? 3 : 2, s_info.address);
}

/**
 * @brief Reject absent or implausible coordinate ranges before scaling touch positions.
 * @param[in] width Raw X span; height is the raw Y span.
 * @return true if both spans are 2..4096; no state changes.
 */
static bool touch_range_valid(uint16_t width, uint16_t height)
{
    return width >= 2U && height >= 2U && width <= 4096U && height <= 4096U;
}

/**
 * @brief Select the Goodix live output range, falling back to valid stored configuration.
 * @return 0 after selecting a range, an I2C error if both reads fail, or -ENOTSUP.
 * @note No parameters. Updates s_info in worker context without programming ranges.
 *       Goodix registers 0x8144/0x8146 expose firmware/current resolution; 0x8048
 *       contains writable configuration and can differ from the active range.
 */
static int touch_gt_range(void)
{
    int runtime_error = 0;
    for (unsigned int attempt = 0; attempt < 3U; attempt++)
    {
        uint8_t runtime[6] = {0};
        runtime_error = touch_read_reg(0x8144, runtime, sizeof(runtime));
        if (runtime_error == 0)
        {
            s_info.version = (uint16_t) runtime[0] | ((uint16_t) runtime[1] << 8);
            s_info.raw_width = (uint16_t) runtime[2] | ((uint16_t) runtime[3] << 8);
            s_info.raw_height = (uint16_t) runtime[4] | ((uint16_t) runtime[5] << 8);
            s_info.runtime_width = s_info.raw_width;
            s_info.runtime_height = s_info.raw_height;
            if (touch_range_valid(s_info.raw_width, s_info.raw_height))
            {
                s_info.range_from_runtime = true;
                break;
            }
        }
        if (attempt < 2U) { k_sleep(K_MSEC(20)); }
    }
    uint8_t config[4] = {0};
    s_info.config_error = touch_read_reg(0x8048, config, sizeof(config));
    if (s_info.config_error == 0)
    {
        s_info.config_width = (uint16_t) config[0] | ((uint16_t) config[1] << 8);
        s_info.config_height = (uint16_t) config[2] | ((uint16_t) config[3] << 8);
    }
    if (s_info.range_from_runtime) { return 0; }
    if (s_info.config_error == 0 && touch_range_valid(s_info.config_width, s_info.config_height))
    {
        s_info.raw_width = s_info.config_width;
        s_info.raw_height = s_info.config_height;
        return 0;
    }
    return runtime_error != 0 && s_info.config_error != 0 ? runtime_error : -ENOTSUP;
}

/**
 * @brief Reset the panel connector and identify an FT52xx or supported Goodix controller.
 * @param[out] info Identity/range diagnostics, including partial information on failure.
 * @return 0 if ready, or a GPIO, bus, identity or range error.
 * @note Single worker owner only. Resets cached samples and uses the independent
 *       GPIO-I2C bus; probing does not upload a new Goodix configuration.
 */
int hal_touch_init(hal_touch_info_t *info)
{
    if (info == NULL) { return -EINVAL; }
    s_ready = false;
    memset(&s_info, 0, sizeof(s_info));
    memset(&s_last, 0, sizeof(s_last));
    memset(info, 0, sizeof(*info));
    if (!device_is_ready(s_bus) || !gpio_is_ready_dt(&s_reset) || !gpio_is_ready_dt(&s_int))
    { return -ENODEV; }
    int result = gpio_pin_configure_dt(&s_int, GPIO_INPUT | GPIO_PULL_UP);
    if (result == 0) { result = gpio_pin_configure_dt(&s_reset, GPIO_OUTPUT_ACTIVE); }
    if (result != 0) { return result; }
    k_sleep(K_MSEC(20));
    result = gpio_pin_set_dt(&s_reset, 0); /* active-low reset released */
    if (result != 0) { return result; }
    k_sleep(K_MSEC(150));
    result = gpio_pin_configure_dt(&s_int, GPIO_INPUT);
    if (result != 0) { return result; }
    uint8_t data[5] = {0};
    s_gt = false; s_info.address = 0x38;
    result = touch_read_reg(0xa1, data, 2);
    if (result == 0 && ((data[0] == 0x30 && data[1] == 0x03) || data[1] == 1 || data[1] == 2))
    {
        memcpy(s_info.controller, "FT52xx", 7);
        s_info.version = ((uint16_t) data[0] << 8) | data[1];
        s_info.raw_width = HAL_DISPLAY_HEIGHT;
        s_info.raw_height = HAL_DISPLAY_WIDTH;
        s_info.swap_xy = true; /* Vendor 0x7016 landscape convention. */
        *info = s_info;
        result = touch_write_reg(0x00, 0); /* working mode */
        if (result == 0) { result = touch_write_reg(0xa4, 0); } /* polling */
        if (result != 0) { return result; }
        s_ready = true;
    }
    else
    {
        static const uint8_t addresses[] = {0x14, 0x5d};
        s_gt = true;
        for (size_t i = 0; i < sizeof(addresses); i++)
        {
            s_info.address = addresses[i];
            memset(data, 0, sizeof(data));
            result = touch_read_reg(0x8140, data, 4);
            if (result == 0 && (memcmp(data, "911", 4) == 0 || memcmp(data, "9147", 4) == 0 ||
                memcmp(data, "1158", 4) == 0 || memcmp(data, "9271", 4) == 0))
            {
                memcpy(s_info.controller, "GT", 2);
                memcpy(s_info.controller + 2, data, 4);
                *info = s_info;
                result = touch_gt_range();
                *info = s_info;
                if (result != 0) { return result; }
                s_info.swap_xy = s_info.raw_width < s_info.raw_height;
                s_ready = true;
                break;
            }
        }
    }
    *info = s_info;
    return s_ready ? 0 : -ENODEV;
}

/**
 * @brief Poll one controller report and scale its first contact into panel coordinates.
 * @param[out] sample Pointer state and contact count, valid on success.
 * @return 0 or a readiness, I2C, protocol or coordinate-range error.
 * @note Single worker owner only. A GT report not marked ready returns the cached
 *       sample; consumed GT reports are acknowledged by clearing their status byte.
 */
int hal_touch_read(hal_touch_sample_t *sample)
{
    if (sample == NULL) { return -EINVAL; }
    if (!s_ready) { return -ENODEV; }
    hal_touch_sample_t next = {0};
    uint16_t x = 0, y = 0;
    int result;
    if (s_gt)
    {
        uint8_t status;
        result = touch_read_reg(0x814e, &status, 1);
        if (result != 0) { return result; }
        if ((status & 0x80U) == 0U) { *sample = s_last; return 0; }
        next.contacts = status & 15U;
        if (next.contacts > 5U)
        {
            (void) touch_write_reg(0x814e, 0);
            return -EPROTO;
        }
        if (next.contacts != 0U)
        {
            uint8_t point[8];
            result = touch_read_reg(0x814f, point, sizeof(point));
            if (result != 0) { return result; }
            x = (uint16_t) point[1] | ((uint16_t) point[2] << 8);
            y = (uint16_t) point[3] | ((uint16_t) point[4] << 8);
            next.pressed = true;
        }
        result = touch_write_reg(0x814e, 0);
        if (result != 0) { return result; }
    }
    else
    {
        uint8_t data[7];
        result = touch_read_reg(0x02, data, sizeof(data));
        if (result != 0) { return result; }
        next.contacts = data[0] & 15U;
        if (next.contacts > 5U) { return -EPROTO; }
        unsigned int event = data[1] >> 6;
        if (next.contacts != 0U && event != 1U && event != 3U)
        {
            if ((data[3] >> 4) == 15U) { return -EPROTO; }
            x = ((uint16_t) (data[1] & 15U) << 8) | data[2];
            y = ((uint16_t) (data[3] & 15U) << 8) | data[4];
            next.pressed = true;
        }
    }
    if (next.pressed && (x >= s_info.raw_width || y >= s_info.raw_height)) { return -ERANGE; }
    uint16_t width = s_info.raw_width, height = s_info.raw_height;
    if (s_info.swap_xy)
    {
        uint16_t temp = x; x = y; y = temp;
        temp = width; width = height; height = temp;
    }
    if (next.pressed)
    {
        x = (uint16_t) ((uint32_t) x * (HAL_DISPLAY_WIDTH - 1U) / (width - 1U));
        y = (uint16_t) ((uint32_t) y * (HAL_DISPLAY_HEIGHT - 1U) / (height - 1U));
    }
    next.x = next.pressed ? x : s_last.x;
    next.y = next.pressed ? y : s_last.y;
    s_last = next;
    *sample = next;
    return 0;
}
