/** @file fct.h @brief Platform-independent functional-test control API. */
#ifndef FCT_FCT_H
#define FCT_FCT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FCT_REASON_SIZE 96U
typedef enum
{
    FCT_NOT_RUN,
    FCT_RUNNING,
    FCT_PASS,
    FCT_FAIL,
    FCT_SKIP,
    FCT_CANCELLED
} fct_state_t;

typedef struct
{
    const char *id;
    const char *description;
    bool interactive;
    uint32_t timeout_ms; /* Zero: explicit stop only, no elapsed-time limit. */
} fct_case_info_t;

typedef struct
{
    fct_state_t state;
    uint32_t elapsed_ms;
    char reason[FCT_REASON_SIZE];
} fct_result_t;

/**
 * @brief Initialize the single test worker and its request queue.
 * @param[in] output Optional log callback. It can run in worker context and must
 *                   consume or copy the text before returning.
 * @return 0 on success or a negative errno on failure.
 */
int fct_init(void (*output)(const char *text));
size_t fct_count(void);
const fct_case_info_t *fct_info(size_t index);
const char *fct_state_name(fct_state_t state);

/**
 * @brief Copy the current in-memory result for one registered test.
 * @param[in] index Test registry index.
 * @param[out] out Caller-owned snapshot of the result.
 * @return 0 on success or -EINVAL for invalid arguments or before initialization.
 */
int fct_result(size_t index, fct_result_t *out);
bool fct_busy(void);

/**
 * @brief Submit a test session to the worker.
 * @param[in] id Registered test ID or "all". Batch runs skip interactive cases.
 * @return 0 if queued or a negative errno if rejected. Read the outcome with fct_result().
 */
int fct_start(const char *id);

/**
 * @brief Request cooperative cancellation of the current session.
 * @return 0 if requested, -EALREADY if idle, or -EAGAIN before initialization.
 * @note The worker can still be busy with device cleanup after this returns.
 */
int fct_stop(void);

/**
 * @brief Record the operator's verdict for a test awaiting confirmation.
 * @param[in] passed True if the observed hardware behavior is correct.
 * @return 0 if accepted, -EINVAL if confirmation is unavailable, or -EAGAIN
 *         before initialization.
 */
int fct_confirm(bool passed);
int fct_i2c_probe(uint16_t address);

#endif
