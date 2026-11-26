/** @file fct_internal.h @brief Worker/test boundary, not a public contract. */
#ifndef FCT_INTERNAL_H
#define FCT_INTERNAL_H

#include "fct/fct.h"
#include "fct/can_test.h"
#include "fct/eeprom_test.h"

/** Worker-owned context for one case, including a snapshot of request parameters. */
typedef struct
{
    uint32_t started_ms;
    uint32_t timeout_ms;
    char reason[FCT_REASON_SIZE];
    char failure_reason[FCT_REASON_SIZE];
    fct_can_request_t can_request;
    fct_eeprom_read_t eeprom_read;
} fct_context_t;

void fct_output(const char *format, ...);

/**
 * @brief Check the session's cancel flag and the case's elapsed-time limit.
 * @param[in] context Active case context.
 * @return -ECANCELED if stopped, -ETIMEDOUT if expired, or 0 to continue.
 * @note Call from task context because the cancel flag is read under a mutex.
 */
int fct_checkpoint(const fct_context_t *context);

/**
 * @brief Sleep in short intervals so the case can react to cancel or timeout.
 * @param[in] context Active case context.
 * @param[in] delay_ms Requested delay in milliseconds.
 * @return 0 after the delay or the negative errno from fct_checkpoint().
 */
int fct_sleep(const fct_context_t *context, uint32_t delay_ms);
int fct_wait_confirmation(const fct_context_t *context);
int fct_run_eeprom_read(fct_context_t *context);
int fct_run_eeprom_test(fct_context_t *context);
int fct_run_tls(fct_context_t *context);
int fct_run_dma2d(fct_context_t *context);
int fct_run_lcd_dma2d(fct_context_t *context);
int fct_run_touch(fct_context_t *context);
int fct_run_lcd(fct_context_t *context);
int fct_run_lvgl_draw_cpu(fct_context_t *context);
int fct_run_lvgl_draw_dma2d(fct_context_t *context);
void fct_lvgl_init(void);
int fct_run_lvgl_partial_cpu(fct_context_t *context);
int fct_run_lvgl_partial_dma2d(fct_context_t *context);
int fct_run_lvgl_cpu(fct_context_t *context);
int fct_run_lvgl_dma2d(fct_context_t *context);
int fct_run_led(fct_context_t *context);
int fct_run_keys(fct_context_t *context);
int fct_run_gpio(fct_context_t *context);
int fct_run_i2c(fct_context_t *context);
int fct_run_ethernet(fct_context_t *context);
int fct_run_ethernet_tx(fct_context_t *context);
int fct_run_lwip(fct_context_t *context);
int fct_run_can_loopback(fct_context_t *context);
int fct_run_can_tx(fct_context_t *context);
int fct_run_can_rx(fct_context_t *context);
/* A single bounded dispatch iteration, also used by host unit tests. */
int fct_process_next(uint32_t timeout_ms);

#endif
