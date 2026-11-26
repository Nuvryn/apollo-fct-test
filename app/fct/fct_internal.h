/** @file fct_internal.h @brief Internal context and helpers shared by the FCT scheduler and cases. */
#ifndef FCT_INTERNAL_H
#define FCT_INTERNAL_H

#include "fct/fct.h"
#include "fct/can_test.h"
#include "fct/eeprom_test.h"

/** Per-case worker-stack context; test handlers must not retain it after returning. */
typedef struct
{
    uint32_t started_ms;                   /* System tick at case start, in milliseconds. */
    uint32_t timeout_ms;                   /* Overall case timeout; zero disables the limit. */
    char reason[FCT_REASON_SIZE];          /* Success explanation supplied by the test handler. */
    char failure_reason[FCT_REASON_SIZE];  /* Optional failure detail overriding generic error text. */
    fct_can_request_t can_request;         /* Session CAN request copy, used by the corresponding cases. */
    fct_eeprom_read_t eeprom_read;          /* Session EEPROM read parameter copy. */
} fct_context_t;

/**
 * @brief Format a test log message and invoke the output callback synchronously.
 * @param[in] format printf-style format string matching the variadic arguments.
 * @note No return value. Truncates text beyond 191 bytes. Thread context only;
 *       emits nothing if no callback is configured.
 */
void fct_output(const char *format, ...);

/**
 * @brief Check session cancellation and the case deadline between test operations.
 * @param[in] context Non-NULL active case context.
 * @return 0 to continue, -ECANCELED if stopped, or -ETIMEDOUT if expired; stop wins.
 * @note Thread context only. Reports state without cleaning up devices;
 *       timeout_ms=0 disables the elapsed-time limit.
 */
int fct_checkpoint(const fct_context_t *context);

/**
 * @brief Wait while remaining responsive to cancellation and the case deadline.
 * @param[in] context Non-NULL active case context.
 * @param[in] delay_ms Requested delay in milliseconds.
 * @return 0 after waiting, or the error reported by fct_checkpoint().
 * @note Thread context only. Checks every 10ms; actual delay may exceed the request.
 */
int fct_sleep(const fct_context_t *context, uint32_t delay_ms);

/**
 * @brief Wait for another thread to submit an operator verdict through fct_confirm().
 * @param[in] context Non-NULL active case context.
 * @return 0 for operator pass, -EIO for fail, -ECANCELED for stop, or -ETIMEDOUT.
 * @note Worker only. Clears the old verdict on entry and closes acceptance on exit.
 */
int fct_wait_confirmation(const fct_context_t *context);

/* The following fct_run_* handlers execute serially in worker context.
 * Use context to check deadlines, read requests and provide result explanations.
 * Return 0 for pass or a negative error for failure/cancellation. Each handler
 * must clean up its resources before returning; these entries are not ISR-safe.
 */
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
/**
 * @brief Receive and dispatch one complete session for the worker loop or host tests.
 * @param[in] timeout_ms Queue wait limit only; accepts OSAL_WAIT_FOREVER.
 * @return 0 after dispatch (query case results separately), or a queue receive error.
 * @note Single consumer only. Releases busy state after execution; does not impose
 *       a session execution deadline of its own.
 */
int fct_process_next(uint32_t timeout_ms);

#endif
