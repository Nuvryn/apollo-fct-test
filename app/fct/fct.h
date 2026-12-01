/**
 * @file fct.h
 * @brief FCT control API for startup code and Shell queries, submissions and verdicts.
 * @note Request admission and test completion are separate: after fct_start()
 *       succeeds, query fct_result() for the outcome. APIs using synchronization
 *       objects require thread context.
 */
#ifndef FCT_FCT_H
#define FCT_FCT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define FCT_REASON_SIZE 96U
/** Case state; NOT_RUN is the initial state and is restored when a case is selected again. */
typedef enum
{
    FCT_NOT_RUN,
    FCT_RUNNING,
    FCT_PASS,
    FCT_FAIL,
    FCT_SKIP,
    FCT_CANCELLED
} fct_state_t;

/** Read-only registry data; interactive cases require individual selection and are skipped by all. */
typedef struct
{
    const char *id;
    const char *description;
    bool interactive;
    uint32_t timeout_ms; /* Overall case timeout in milliseconds; zero disables the limit. */
    const char *command; /* Complete launch syntax, including parameterized cases. */
    const char *prepare; /* Operator prerequisites; printed before hardware is exercised. */
    const char *action;  /* What to do during the test and when to confirm/stop. */
    const char *expect;  /* Observable passing behavior and relevant scope limits. */
} fct_case_info_t;

/** RAM-only result snapshot; elapsed time and reason are filled when case processing ends. */
typedef struct
{
    fct_state_t state;
    uint32_t elapsed_ms;
    char reason[FCT_REASON_SIZE];
} fct_result_t;

/**
 * @brief Create the FCT worker, state mutex and request queue once from main().
 * @param[in] output Optional log callback; consume or copy text before returning.
 * @return 0 on success, -EALREADY if initialized, or a negative OSAL creation error.
 * @note Call from a single startup thread. The callback may run in worker context.
 *       Initialization does not start any tests automatically.
 */
int fct_init(void (*output)(const char *text));

/**
 * @brief Get the case count for registry listings and result traversal.
 * @return Number of registered cases.
 * @note No parameters or side effects. Valid before initialization.
 */
size_t fct_count(void);

/**
 * @brief Get a case's fixed metadata and operator instructions by index.
 * @param[in] index Registry index in the range 0 to fct_count()-1.
 * @return Pointer to read-only registry data, or NULL if out of range.
 * @note Valid before initialization. Do not modify or free the returned object.
 */
const fct_case_info_t *fct_info(size_t index);

/**
 * @brief Convert a case state to its log name.
 * @param[in] state State to convert.
 * @return Static string, or "INVALID" for an unknown state.
 * @note No side effects. Valid before initialization; do not free the string.
 */
const char *fct_state_name(fct_state_t state);

/**
 * @brief Copy a case result under the mutex, including while tests are running.
 * @param[in] index Case index.
 * @param[out] out Caller-owned result snapshot.
 * @return 0 on success; -EINVAL if uninitialized, out of range or out is NULL.
 * @note Thread context only. Does not modify case state.
 */
int fct_result(size_t index, fct_result_t *out);

/**
 * @brief Check for a queued, running or cleaning-up session, or an active I2C probe.
 * @return true while busy; false if idle or not yet initialized.
 * @note No parameters; thread context only. This is a snapshot; submission APIs
 *       make the authoritative admission decision.
 */
bool fct_busy(void);

/**
 * @brief Submit an ordinary case or automatic batch and return after admission.
 * @param[in] id Registered case name or "all", which skips interactive cases.
 * @return 0 if queued, -EINVAL if uninitialized or missing parameters, -ENOENT
 *         for an unknown case, -EBUSY if occupied, or another negative queue error.
 * @note Thread context only. Resets selected results and reserves the session;
 *       admission does not mean pass. can-tx, can-rx and eeprom-read require
 *       their dedicated parameterized submission APIs.
 */
int fct_start(const char *id);

/**
 * @brief Request cancellation of the current session at its checkpoints.
 * @return 0 if flagged, -EALREADY if idle, or -EAGAIN before initialization.
 * @note No parameters; thread context only. Does not forcibly abort the worker;
 *       test execution or cleanup may still be in progress after return.
 */
int fct_stop(void);

/**
 * @brief Submit an operator verdict to the case awaiting confirmation.
 * @param[in] passed true for pass, false for fail.
 * @return 0 if accepted, -EINVAL if not waiting, already confirmed or cancelled,
 *         or -EAGAIN before initialization.
 * @note Thread context only. Updates confirmation state; the worker records the final result.
 */
int fct_confirm(bool passed);

/**
 * @brief Probe an address on the test I2C bus synchronously in the calling thread.
 * @param[in] address Nonreserved 7-bit address in the range 0x08..0x77.
 * @return 0 for ACK, -EINVAL if uninitialized or invalid, -EBUSY if occupied,
 *         -ENODEV without a bus, or another negative transfer error.
 * @note Thread context only. Reserves the session without queueing; ACK does not
 *       prove device functionality.
 */
int fct_i2c_probe(uint16_t address);

#endif
