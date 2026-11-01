/** @file eeprom_test.h @brief Explicit AT24C02 diagnostics. */
#ifndef FCT_EEPROM_TEST_H
#define FCT_EEPROM_TEST_H
#include <stdint.h>
typedef struct
{
    uint16_t offset;
    uint16_t length;
} fct_eeprom_read_t;
/* Queued on the single FCT worker; read range must fit in 256 bytes. */
int fct_start_eeprom_read(const fct_eeprom_read_t *request);
int fct_eeprom_parse_read(const char *offset, const char *length, fct_eeprom_read_t *request);
#endif
