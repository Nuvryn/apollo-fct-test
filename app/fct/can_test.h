/** @file can_test.h @brief Explicit parameters for external classic-CAN tests. */
#ifndef FCT_CAN_TEST_H
#define FCT_CAN_TEST_H
#include <stdbool.h>
#include "hal/hal_can.h"

typedef enum
{
    FCT_CAN_TX,
    FCT_CAN_RX
} fct_can_operation_t;
typedef struct
{
    fct_can_operation_t operation;
    uint32_t bitrate;
    hal_can_msg_t message;
    uint32_t wait_ms;
} fct_can_request_t;

/**
 * @brief Validate and submit external CAN TX or RX; all never selects these implicitly.
 * @param[in] request Non-NULL complete request, copied by value on admission.
 * @return 0 if queued, -EINVAL for invalid parameters, or another admission error.
 * @note Thread context only. Submits work; success does not prove external CAN communication.
 */
int fct_start_can(const fct_can_request_t *request);
/**
 * @brief Check operation, bitrate, timeout and classic data-frame bounds.
 * @param[in] request Request to validate, or NULL to reject.
 * @return 0 or -EINVAL; no hardware access or queue submission.
 */
int fct_can_validate(const fct_can_request_t *request);
/**
 * @brief Parse Shell strings into a validated external CAN request.
 * @param[in] transmit TX/RX selection; bitrate, format and id describe the bus/frame.
 * @param[in] data_or_wait TX paired hex digits or "-"; RX wait time in milliseconds.
 * @param[out] output Complete request, modified only on success.
 * @return 0 or -EINVAL; no test is submitted by parsing.
 */
int fct_can_parse(bool transmit, const char *bitrate, const char *format,
    const char *id, const char *data_or_wait, fct_can_request_t *output);
#endif
