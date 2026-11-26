/** @file eeprom_test.h @brief Explicit AT24C02 diagnostics. */
#ifndef FCT_EEPROM_TEST_H
#define FCT_EEPROM_TEST_H
#include <stdint.h>
typedef struct
{
    uint16_t offset;
    uint16_t length;
} fct_eeprom_read_t;
/**
 * @brief Validate the range and submit an AT24C02 read-only test.
 * @param[in] request Offset and nonzero length within 256 bytes; copied on admission.
 * @return 0 if queued, -EINVAL for a NULL request or invalid range, or an admission error.
 * @note Thread context only. The worker performs the I2C read; query fct_result() for its outcome.
 */
int fct_start_eeprom_read(const fct_eeprom_read_t *request);
/**
 * @brief Parse an offset and nonzero length fitting the AT24C02's 256-byte address space.
 * @param[in] offset Start-address string; length is the byte-count string.
 * @param[out] request Validated range, written only on success.
 * @return 0 or -EINVAL; performs no I2C access or queue submission.
 */
int fct_eeprom_parse_read(const char *offset, const char *length, fct_eeprom_read_t *request);
#endif
