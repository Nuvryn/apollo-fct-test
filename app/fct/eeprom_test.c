/** @file eeprom_test.c @brief AT24C02 limited-write test with verified restoration. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fct/fct_internal.h"
#include "hal/hal_dev.h"
#include "osal/osal.h"
#include "support/test_fixture.h"

#define EEPROM_ADDRESS 0x50U
#define EEPROM_SIZE 256U
#define EEPROM_PAGE_SIZE 8U
#define EEPROM_TEST_OFFSET 0xf8U
#define EEPROM_WRITE_WAIT_MS 20U

/**
 * @brief Parse a base-detected number beginning with a digit and consuming the whole string.
 * @param[in] text Numeric string; value is the non-NULL output storage.
 * @return 0 or -EINVAL. Sets errno during parsing; output is not valid on failure.
 */
static int eeprom_number(const char *text, unsigned long *value)
{
    char *end;
    if (text == NULL || text[0] < '0' || text[0] > '9')
    {
        return -EINVAL;
    }
    errno = 0;
    *value = strtoul(text, &end, 0);
    return errno == 0 && *end == '\0' ? 0 : -EINVAL;
}
/**
 * @brief Parse a nonempty AT24C02 read range without truncating out-of-range input.
 * @param[in] offset Start address string; length is the byte-count string.
 * @param[out] request Validated request, written only on success.
 * @return 0 or -EINVAL; parsing performs no I2C access and queues no work.
 */
int fct_eeprom_parse_read(const char *offset, const char *length, fct_eeprom_read_t *request)
{
    unsigned long start, count;
    if (request == NULL || eeprom_number(offset, &start) != 0 || eeprom_number(length, &count) != 0 ||
        start >= EEPROM_SIZE || count == 0U || count > EEPROM_SIZE - start)
    {
        return -EINVAL;
    }
    *request = (fct_eeprom_read_t){.offset = (uint16_t) start, .length = (uint16_t) count};
    return 0;
}
/**
 * @brief Perform an AT24C02 random read using an address write followed by repeated START.
 * @param[in] bus Ready I2C bus; offset and length describe a previously validated range.
 * @param[out] buffer Storage for length bytes, retained until the synchronous transfer ends.
 * @return HAL transfer status. Worker context only; does not alter EEPROM data.
 */
static int eeprom_read(hal_i2c_bus_t bus, uint16_t offset, uint8_t *buffer, uint16_t length)
{
    uint8_t address = (uint8_t) offset;
    /* Select the byte address and issue a repeated START for the AT24C02 random read. */
    hal_i2c_msg_t messages[] = {
        {.addr = EEPROM_ADDRESS, .flags = HAL_I2C_WR | HAL_I2C_NO_STOP, .buf = &address, .len = 1},
        {.addr = EEPROM_ADDRESS, .flags = HAL_I2C_RD, .buf = buffer, .len = length}};
    return hal_i2c_transfer(bus, messages, 2);
}
/**
 * @brief ACK-poll after a page write until the device responds or 20ms elapses.
 * @param[in] bus Ready I2C bus.
 * @return 0 for a ready device, or -ETIMEDOUT if probes keep failing.
 * @note Sleeps in worker context. Intentionally does not check session cancellation
 *       because a write cycle must finish before backup restoration is attempted.
 */
static int eeprom_ready(hal_i2c_bus_t bus)
{
    uint32_t start_ms = osal_get_tick_ms();
    hal_i2c_msg_t probe = {.addr = EEPROM_ADDRESS, .flags = HAL_I2C_WR};
    do
    {
        if (hal_i2c_transfer(bus, &probe, 1) == 0)
        {
            return 0;
        }
        if (osal_get_tick_ms() - start_ms >= EEPROM_WRITE_WAIT_MS)
        {
            return -ETIMEDOUT;
        }
        osal_delay_ms(1);
    } while (true);
}
/**
 * @brief Write a validated range as page-bounded chunks and wait after every attempt.
 * @param[in] bus Ready bus; offset is the starting address, buffer holds length bytes.
 * @return 0 after all writes, otherwise the first transfer or readiness error.
 * @note Synchronous worker helper used for test patterns and backup restoration.
 *       A failed call can still have modified device contents.
 */
static int eeprom_write(hal_i2c_bus_t bus, uint16_t offset, const uint8_t *buffer, uint16_t length)
{
    while (length > 0U)
    {
        uint8_t payload[EEPROM_PAGE_SIZE + 1U];
        /* Crossing a page boundary in one write wraps within that page. */
        uint16_t chunk = EEPROM_PAGE_SIZE - offset % EEPROM_PAGE_SIZE;
        if (chunk > length)
        {
            chunk = length;
        }
        payload[0] = (uint8_t) offset;
        memcpy(&payload[1], buffer, chunk);
        hal_i2c_msg_t message = {.addr = EEPROM_ADDRESS, .flags = HAL_I2C_WR, .buf = payload, .len = (uint16_t) (chunk + 1U)};
        int result = hal_i2c_transfer(bus, &message, 1);
        /* Even on a transfer error, the device may have accepted some bytes.
         * Wait for any internal write cycle before callers attempt restoration.
         */
        int ready = eeprom_ready(bus);
        if (result != 0 || ready != 0)
        {
            return result != 0 ? result : ready;
        }
        offset += chunk;
        buffer += chunk;
        length -= chunk;
    }
    return 0;
}
/**
 * @brief Print addressed hex rows, including backups needed for manual data recovery.
 * @param[in] offset Display address; data holds length bytes to print.
 * @note No return value. Uses synchronous worker log output without changing device data.
 */
static void eeprom_dump(uint16_t offset, const uint8_t *data, uint16_t length)
{
    for (uint16_t idx = 0; idx < length; idx += 16U)
    {
        char line[64];
        int used = snprintf(line, sizeof(line), "%02x:", (unsigned int) (offset + idx));
        for (uint16_t col = 0; col < 16U && idx + col < length; col++)
        {
            used += snprintf(line + used, sizeof(line) - (size_t) used, " %02x", data[idx + col]);
        }
        fct_output("%s", line);
    }
}
/**
 * @brief Execute the submitted read-only range and print its bytes.
 * @param[in,out] context Worker context with validated read parameters and result text.
 * @return 0 on a successful read, or a bus, checkpoint or transfer error.
 * @note The internal address-pointer write selects data; it is not an EEPROM data write.
 */
int fct_run_eeprom_read(fct_context_t *context)
{
    uint8_t data[EEPROM_SIZE];
    hal_i2c_bus_t bus = hal_i2c_get_bus(support_test_i2c_name());
    if (bus == NULL)
    {
        return -ENODEV;
    }
    int result = fct_checkpoint(context);
    if (result == 0)
    {
        result = eeprom_read(bus, context->eeprom_read.offset, data, context->eeprom_read.length);
    }
    if (result == 0)
    {
        eeprom_dump(context->eeprom_read.offset, data, context->eeprom_read.length);
    }
    (void) snprintf(context->reason, sizeof(context->reason), "AT24C02 read %u bytes at 0x%02x; no data writes",
        context->eeprom_read.length, context->eeprom_read.offset);
    return result;
}
/**
 * @brief Back up the last page, verify three test patterns, then restore and verify it.
 * @param[in,out] context Worker context receiving success text or a restoration failure detail.
 * @return 0 only if pattern checks and restoration succeed; otherwise a negative error.
 * @note Writes only 0xf8..0xff. Once any write is attempted, restoration runs even
 *       after cancellation. Power loss can interrupt restoration; the backup is logged first.
 */
int fct_run_eeprom_test(fct_context_t *context)
{
    uint8_t backup[EEPROM_PAGE_SIZE], pattern[EEPROM_PAGE_SIZE], readback[EEPROM_PAGE_SIZE];
    hal_i2c_bus_t bus = hal_i2c_get_bus(support_test_i2c_name());
    if (bus == NULL)
    {
        return -ENODEV;
    }
    int result = eeprom_read(bus, EEPROM_TEST_OFFSET, backup, sizeof(backup));
    if (result != 0)
    {
        return result;
    } /* Never write without a complete backup. */
    fct_output("EEPROM test page 0xf8..0xff backup (retain for power-loss recovery):");
    eeprom_dump(EEPROM_TEST_OFFSET, backup, sizeof(backup));
    bool modified = false;
    for (unsigned int pass = 0; result == 0 && pass < 3U; pass++)
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            break;
        }
        for (unsigned int idx = 0; idx < sizeof(pattern); idx++)
        {
            pattern[idx] = pass == 0U ? 0x55U : (pass == 1U ? 0xaaU : (uint8_t) (EEPROM_TEST_OFFSET + idx));
        }
        modified = true; /* A failed transfer may still have changed data. */
        result = eeprom_write(bus, EEPROM_TEST_OFFSET, pattern, sizeof(pattern));
        if (result == 0)
        {
            result = eeprom_read(bus, EEPROM_TEST_OFFSET, readback, sizeof(readback));
        }
        if (result == 0 && memcmp(pattern, readback, sizeof(pattern)) != 0)
        {
            result = -EIO;
        }
    }
    if (modified)
    {
        /* Cleanup deliberately ignores stop/deadline until this bounded restore
         * completes; cancellation must not leave the test pattern behind.
         */
        int restore = eeprom_write(bus, EEPROM_TEST_OFFSET, backup, sizeof(backup));
        if (restore == 0)
        {
            restore = eeprom_read(bus, EEPROM_TEST_OFFSET, readback, sizeof(readback));
        }
        if (restore == 0 && memcmp(backup, readback, sizeof(backup)) != 0)
        {
            restore = -EIO;
        }
        if (restore != 0)
        {
            fct_output("EEPROM RESTORE FAILED (%d); original page may be lost; backup:", restore);
            eeprom_dump(EEPROM_TEST_OFFSET, backup, sizeof(backup));
            (void) snprintf(context->failure_reason, sizeof(context->failure_reason),
                "RESTORE FAILED 0xf8 backup: %02x %02x %02x %02x %02x %02x %02x %02x",
                backup[0], backup[1], backup[2], backup[3], backup[4], backup[5], backup[6], backup[7]);
            return -EIO;
        }
        fct_output("EEPROM original page restored and verified (test status %d)", result);
    }
    (void) snprintf(context->reason, sizeof(context->reason), "AT24C02 0xf8..0xff: 55/AA/address verified; original restored");
    return result;
}
