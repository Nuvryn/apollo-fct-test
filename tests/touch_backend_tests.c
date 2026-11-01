/** @file touch_backend_tests.c @brief Real touch adapter protocol and coordinate lifecycle. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include "hal/hal_touch.h"

const struct device test_display = {0};
static int s_model, s_error, s_write_error;
static uint16_t s_gt_address = 0x14;
static bool s_config_zero, s_runtime_zero;
static unsigned int s_runtime_reads;
static bool s_swapped, s_bad_geometry, s_scaled, s_devices = true;
static uint8_t s_status, s_event;
static uint16_t s_raw_x, s_raw_y;
static unsigned int s_ack, s_ft_writes, s_delays;
bool device_is_ready(const struct device *device) { assert(device == &test_display); return s_devices; }
bool gpio_is_ready_dt(const struct gpio_dt_spec *spec) { (void) spec; return s_devices; }
int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, unsigned int flags)
{
    assert((spec->pin == 8U && flags == GPIO_OUTPUT_ACTIVE) ||
        (spec->pin == 7U && (flags == GPIO_INPUT || flags == (GPIO_INPUT | GPIO_PULL_UP))));
    return 0;
}
int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value) { assert(spec->pin == 8U && value == 0); return 0; }
void k_sleep(int ms) { assert(ms == 20 || ms == 150); s_delays++; }
int i2c_write_read(const struct device *dev, uint16_t address, const void *write_buf,
    size_t write_size, void *read_buf, size_t read_size)
{
    assert(dev == &test_display);
    if (s_error != 0) { return s_error; }
    const uint8_t *reg = write_buf;
    uint8_t *data = read_buf;
    memset(data, 0, read_size);
    if (s_model == 0 && address == 0x38)
    {
        assert(write_size == 1U);
        if (reg[0] == 0xa1) { assert(read_size == 2); data[0] = 0x30; data[1] = 3; }
        else
        {
            assert(reg[0] == 2 && read_size == 7);
            data[0] = s_status;
            data[1] = (uint8_t) ((s_event << 6) | (s_raw_x >> 8)); data[2] = (uint8_t) s_raw_x;
            data[3] = (uint8_t) (s_raw_y >> 8); data[4] = (uint8_t) s_raw_y;
        }
        return 0;
    }
    if (s_model != 0 && address == s_gt_address)
    {
        assert(write_size == 2U);
        uint16_t number = ((uint16_t) reg[0] << 8) | reg[1];
        if (number == 0x8140)
        {
            assert(read_size == 4);
            memcpy(data, s_model == 1 ? "911" : "xxxx", 4);
        }
        else if (number == 0x8144)
        {
            assert(read_size == 6);
            s_runtime_reads++;
            uint16_t x = s_bad_geometry || s_runtime_zero ? 0 :
                (s_swapped ? (s_scaled ? 480 : 600) : (s_scaled ? 800 : 1024));
            uint16_t y = s_runtime_zero ? 0 : (s_swapped ? (s_scaled ? 800 : 1024) : (s_scaled ? 480 : 600));
            data[0] = 0x34; data[1] = 0x12;
            data[2] = (uint8_t) x; data[3] = (uint8_t) (x >> 8);
            data[4] = (uint8_t) y; data[5] = (uint8_t) (y >> 8);
        }
        else if (number == 0x8048)
        {
            assert(read_size == 4);
            uint16_t x = s_bad_geometry || s_config_zero ? 0 : (s_swapped ? (s_scaled ? 480 : 600) : (s_scaled ? 800 : 1024));
            uint16_t y = s_config_zero ? 0 : (s_swapped ? (s_scaled ? 800 : 1024) : (s_scaled ? 480 : 600));
            data[0] = (uint8_t) x; data[1] = (uint8_t) (x >> 8);
            data[2] = (uint8_t) y; data[3] = (uint8_t) (y >> 8);
        }
        else if (number == 0x814e) { assert(read_size == 1); data[0] = s_status; }
        else
        {
            assert(number == 0x814f && read_size == 8);
            data[1] = (uint8_t) s_raw_x; data[2] = (uint8_t) (s_raw_x >> 8);
            data[3] = (uint8_t) s_raw_y; data[4] = (uint8_t) (s_raw_y >> 8);
        }
        return 0;
    }
    return -EIO;
}
int i2c_write(const struct device *dev, const uint8_t *data, size_t size, uint16_t address)
{
    assert(dev == &test_display);
    if (s_error != 0) { return s_error; }
    if (s_write_error != 0) { return s_write_error; }
    if (address == 0x38)
    {
        assert(size == 2 && (data[0] == 0 || data[0] == 0xa4) && data[1] == 0);
        s_ft_writes++;
    }
    else
    {
        assert(address == s_gt_address && size == 3 && data[0] == 0x81 && data[1] == 0x4e && data[2] == 0);
        s_ack++;
    }
    return 0;
}
int main(void)
{
    hal_touch_info_t info;
    hal_touch_sample_t sample;
    assert(hal_touch_read(&sample) == -ENODEV && hal_touch_init(NULL) == -EINVAL);
    assert(hal_touch_init(&info) == 0 && info.address == 0x38 && info.swap_xy);
    assert(strcmp(info.controller, "FT52xx") == 0 && info.version == 0x3003 && s_ft_writes == 2);
    s_status = 1; s_raw_x = 599; s_raw_y = 1023; s_event = 0;
    assert(hal_touch_read(&sample) == 0 && sample.pressed && sample.x == 1023 && sample.y == 599);
    s_event = 2;
    assert(hal_touch_read(&sample) == 0 && sample.pressed);
    s_event = 1;
    assert(hal_touch_read(&sample) == 0 && !sample.pressed && sample.x == 1023);
    s_status = 0;
    assert(hal_touch_read(&sample) == 0 && !sample.pressed);
    s_status = 6;
    assert(hal_touch_read(&sample) == -EPROTO);
    s_status = 1; s_event = 0; s_raw_x = 600;
    assert(hal_touch_read(&sample) == -ERANGE);
    s_model = 1; s_status = 0x81; s_raw_x = 1023; s_raw_y = 599;
    assert(hal_touch_init(&info) == 0 && info.address == 0x14 && !info.swap_xy);
    assert(strcmp(info.controller, "GT911") == 0);
    assert(hal_touch_read(&sample) == 0 && sample.pressed && sample.x == 1023 && s_ack == 1);
    s_status = 0; /* no new frame must retain last contact */
    assert(hal_touch_read(&sample) == 0 && sample.pressed && s_ack == 1);
    s_status = 0x80;
    assert(hal_touch_read(&sample) == 0 && !sample.pressed && s_ack == 2);
    s_status = 0x86;
    assert(hal_touch_read(&sample) == -EPROTO && s_ack == 3);
    s_swapped = true;
    assert(hal_touch_init(&info) == 0 && info.swap_xy);
    s_status = 0x81; s_raw_x = 599; s_raw_y = 1023;
    assert(hal_touch_read(&sample) == 0 && sample.x == 1023 && sample.y == 599);
    s_gt_address = 0x5d;
    assert(hal_touch_init(&info) == 0 && info.address == 0x5d);
    s_write_error = -EIO;
    assert(hal_touch_read(&sample) == -EIO); /* GT frame acknowledgement failure */
    s_write_error = 0;
    s_scaled = true; s_swapped = false;
    assert(hal_touch_init(&info) == 0 && info.raw_width == 800 && info.raw_height == 480);
    s_status = 0x81; s_raw_x = 799; s_raw_y = 479;
    assert(hal_touch_read(&sample) == 0 && sample.x == 1023 && sample.y == 599);
    s_raw_x = 400; s_raw_y = 240;
    assert(hal_touch_read(&sample) == 0 && sample.x == 512 && sample.y == 300);
    s_raw_x = 800;
    assert(hal_touch_read(&sample) == -ERANGE);
    s_swapped = true;
    assert(hal_touch_init(&info) == 0 && info.swap_xy);
    s_raw_x = 479; s_raw_y = 799;
    assert(hal_touch_read(&sample) == 0 && sample.x == 1023 && sample.y == 599);
    s_raw_x = 0; s_raw_y = 0;
    assert(hal_touch_read(&sample) == 0 && sample.x == 0 && sample.y == 0);
    s_scaled = false;
    s_error = -EIO;
    assert(hal_touch_read(&sample) == -EIO);
    s_error = 0; s_swapped = false; s_bad_geometry = true;
    assert(hal_touch_init(&info) == -ENOTSUP && hal_touch_read(&sample) == -ENODEV);
    s_bad_geometry = false;
    s_config_zero = true; s_runtime_reads = 0;
    assert(hal_touch_init(&info) == 0 && info.range_from_runtime && info.raw_width == 1024);
    assert(info.config_width == 0 && info.config_height == 0 && info.version == 0x1234 && s_runtime_reads == 1);
    s_runtime_zero = true; s_runtime_reads = 0;
    assert(hal_touch_init(&info) == -ENOTSUP && s_runtime_reads == 3);
    s_config_zero = false; s_runtime_reads = 0;
    assert(hal_touch_init(&info) == 0 && !info.range_from_runtime && s_runtime_reads == 3);
    assert(info.raw_width == 1024 && info.raw_height == 600);
    s_runtime_zero = false; s_model = 2;
    assert(hal_touch_init(&info) == -ENODEV);
    s_model = 0; s_write_error = -EIO;
    assert(hal_touch_init(&info) == -EIO && hal_touch_read(&sample) == -ENODEV);
    s_write_error = 0;
    s_devices = false;
    assert(hal_touch_init(&info) == -ENODEV);
    assert(hal_touch_read(NULL) == -EINVAL && s_delays != 0);
    puts("PASS: FT/GT identification, byte order, press/release, ready-ack, bounds and errors");
    return 0;
}
