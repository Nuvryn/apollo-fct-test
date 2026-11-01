#include <stddef.h>
#include <stdint.h>
#include <zephyr/device.h>
int i2c_write_read(const struct device *dev, uint16_t addr, const void *write_buf,
    size_t write_size, void *read_buf, size_t read_size);
int i2c_write(const struct device *dev, const uint8_t *data, size_t size, uint16_t addr);
