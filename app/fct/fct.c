/**
 * @file fct.c
 * @brief Schedule board functional tests, operator confirmation, cancellation and results.
 * @details main() calls fct_init() to create the worker. The Shell's cmd_run()
 *          calls fct_start(), then fct_start_request() queues a case index.
 *          fct_worker() receives the request through fct_process_next(), which
 *          uses fct_execute() to invoke the selected fct_run_*() and record its result.
 *          Test execution stays in the FCT worker so the Shell remains available
 *          for queries, stop requests and operator verdicts through fct_confirm().
 * @note Tests must check cancellation and deadlines through fct_checkpoint();
 *       no watchdog thread forcibly terminates them. Mutex-based APIs require
 *       thread context and must not be called from an ISR.
 */
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "fct/fct_internal.h"
#include "osal/osal.h"
#include "hal/hal_dev.h"
#include "hal/hal_i2c.h"
#include "support/test_fixture.h"
#include "support/lcd_log.h"

/** Pair public case information with its handler; the index also identifies its result. */
typedef struct
{
    fct_case_info_t info;
    int (*run)(fct_context_t *context);
} fct_case_t;

/* The all request follows registry order but skips interactive cases. The flag
 * also requires explicit selection for external traffic and write tests; it does
 * not imply that every flagged case waits for operator confirmation.
 */
static const char s_display_prepare[] =
    "Connect the 7-inch 1024x600 RGB LCD to J3 with power off; check pin 1; use external 12V power.";
static const char s_display_action[] =
    "Observe the full sequence; when asked, enter fct confirm pass|fail; fct stop cancels.";
static const char s_lcd_expect[] =
    "Red/green/blue/white/black, color bars and grid; correct colors, complete borders, no missing lines.";
static const char s_lvgl_expect[] =
    "Animated scene and timing/pixel-check output; inspect the image, then confirm. Processing FPS is not panel refresh FPS.";
static const char s_partial_expect[] =
    "Moving dirty regions; pixel checks and FPS/CPU-idle/background-latency statistics. Compare CPU and DMA2D runs.";
static const char s_can_prepare[] =
    "P10=CAN, shared USB OTG unused; CAN_H/L and GND to an active peer; same bitrate, bus termination at both ends.";
static const char s_eth_prepare[] =
    "Connect LAN8720 RJ45 to PC Ethernet; set that adapter to e.g. 192.168.88.200/24; board=192.168.88.210/24.";
static const fct_case_t s_cases[] = {
    {{"gpio", "GPIO controller readiness only; no electrical test", false, 1000,
        "fct run gpio", "Power the board; GPIO controllers for the onboard LEDs and keys must be available.",
        "No button operation or external wiring needed; wait for the result.",
        "PASS when the GPIO controllers are ready; LED/key electrical behavior is not exercised."}, fct_run_gpio},
    {{"i2c", "I2C2 controller readiness only; no device function test", false, 1000,
        "fct run i2c", "Power the board; I2C2 uses PH4=SCL, PH5=SDA.",
        "Wait for the controller check; use fct i2c probe 0x50 for a separate EEPROM ACK check.",
        "PASS means I2C2 is ready; use EEPROM tests to verify an actual device."}, fct_run_i2c},
    {{"led", "Observe DS0/DS1 blinking, then fct confirm pass|fail", true, 30000,
        "fct run led", "Keep onboard DS0/PB1 and DS1/PB0 visible.",
        "Watch both LEDs; after the confirmation prompt, enter fct confirm pass|fail.",
        "DS0 flashes three times, then DS1 flashes three times; both end off."}, fct_run_led},
    {{"keys", "Release all keys, then press/release WK_UP KEY2 KEY1 KEY0", true, 60000,
        "fct run keys", "Release WK_UP, KEY2, KEY1 and KEY0 before starting; keep them released for idle sampling.",
        "Press then release the named key in order: WK_UP, KEY2, KEY1, KEY0.",
        "Each press/release is detected; PASS after all four, with no manual confirmation."}, fct_run_keys},
    {{"lwip", "lwIP UDP/IPv4 software loopback only; no Ethernet PHY test", false, 3000,
        "fct run lwip", "The lwIP software stack must have initialized at boot; no cable or PC is needed.",
        "Wait for the automatic loopback result.",
        "UDP payloads match on 127.0.0.1; use ethernet to test LAN8720 and the cable."}, fct_run_lwip},
    {{"can-loopback", "Classic CAN1 internal loopback, std/ext; no P10/transceiver test", false, 3000,
        "fct run can-loopback", "CAN1 must be available; external peer and cable are not required.",
        "Wait for internal standard/extended frame checks.",
        "Both frames return with matching ID, length and payload; external CAN wiring is not verified."}, fct_run_can_loopback},
    {{"can-tx", "Classic CAN external transmit; active peer ACK required", true, 7000,
        "fct can tx <bitrate> <std|ext> <id> <hex|->", s_can_prepare,
        "Example: fct can tx 500000 std 0x123 01020304; peer must ACK, not listen-only; verify its capture.",
        "TX completes and controller stays error-active; confirm the payload in the peer's capture."}, fct_run_can_tx},
    {{"can-rx", "Classic CAN external receive; matching peer frame required", true, 7000,
        "fct can rx <bitrate> <std|ext> <id> <wait_ms>", s_can_prepare,
        "Example: fct can rx 500000 std 0x123 3000; have the peer send this format/ID during the wait.",
        "A matching data frame and its payload are printed; controller stays error-active."}, fct_run_can_rx},
    {{"lcd", "1024x600 RGB565 colors/grid; fct confirm pass|fail", true, 60000,
        "fct run lcd", s_display_prepare, s_display_action, s_lcd_expect}, fct_run_lcd},
    {{"dma2d", "DMA2D RGB565 fill/copy SDRAM readback; overwrites display, backlight off", false, 10000,
        "fct run dma2d", "Framebuffer SDRAM and DMA2D must be ready; this overwrites the framebuffer and turns the backlight off.",
        "Wait for automatic fill/copy and pixel-readback checks; no visual confirmation is requested.",
        "PASS after all pixels match; a dark screen is expected during this test."}, fct_run_dma2d},
    {{"lcd-dma2d", "DMA2D LCD colors/grid; fct confirm pass|fail", true, 60000,
        "fct run lcd-dma2d", s_display_prepare, s_display_action, s_lcd_expect}, fct_run_lcd_dma2d},
    {{"tls", "Native Mbed TLS SHA256/PSA RNG/client setup only; no handshake", false, 10000,
        "fct run tls", "Native Mbed TLS/PSA must be enabled; no network connection or TLS server is needed.",
        "Wait for version, SHA256, random-generator and client-context checks.",
        "PASS for the local library checks; no TLS network handshake is attempted."}, fct_run_tls},
    {{"eeprom-read", "AT24C02 read only; requires offset and length", true, 5000,
        "fct eeprom read <offset> <length>", "Onboard AT24C02 at 0x50 on I2C2 (PH4/PH5); offset+length must fit in 256 bytes.",
        "Example: fct eeprom read 0x00 32; wait for hexadecimal data; EEPROM contents are not written.",
        "Requested bytes are printed and the read completes; existing data values depend on prior use."}, fct_run_eeprom_read},
    {{"eeprom-test", "Explicit write test at 0xf8..0xff; backup/restore, power loss may lose data", true, 5000,
        "fct eeprom test", "AT24C02 must respond at 0x50; keep power stable; save important data first (last page 0xf8..0xff is written).",
        "Wait for backup, pattern writes, readback and restore; do not reset or unplug power.",
        "All patterns match and original eight bytes are restored; RESTORE FAILED requires saving the logged backup."}, fct_run_eeprom_test},
    {{"lvgl-cpu", "LVGL software rendering + CPU flush; observe and confirm", true, 120000,
        "fct run lvgl-cpu", s_display_prepare, s_display_action, s_lvgl_expect}, fct_run_lvgl_cpu},
    {{"lvgl-dma2d", "Same LVGL scene + DMA2D flush; observe and confirm", true, 120000,
        "fct run lvgl-dma2d", s_display_prepare, s_display_action, s_lvgl_expect}, fct_run_lvgl_dma2d},
    {{"lvgl-draw-cpu", "SW fill/blend + CPU flush; observe and confirm", true, 120000,
        "fct run lvgl-draw-cpu", s_display_prepare, s_display_action, s_lvgl_expect}, fct_run_lvgl_draw_cpu},
    {{"lvgl-draw-dma2d", "Native DMA2D fill/blend + CPU flush; observe and confirm", true, 120000,
        "fct run lvgl-draw-dma2d", s_display_prepare, s_display_action, s_lvgl_expect}, fct_run_lvgl_draw_dma2d},
    {{"lvgl-partial-cpu", "Dirty regions + CPU copy; background latency and CPU idle", true, 120000,
        "fct run lvgl-partial-cpu", s_display_prepare, s_display_action, s_partial_expect}, fct_run_lvgl_partial_cpu},
    {{"lvgl-partial-dma2d", "Dirty regions + IRQ DMA2D copy; background latency and CPU idle", true, 120000,
        "fct run lvgl-partial-dma2d", s_display_prepare, s_display_action, s_partial_expect}, fct_run_lvgl_partial_dma2d},
    {{"touch", "Identify FT/GT controller; click five LCD targets and confirm", true, 120000,
        "fct run touch", s_display_prepare,
        "Use the LCD's connected touch panel; tap and release each of five targets, then confirm when prompted.",
        "FT/GT controller identity and coordinates print; all five targets register at the touched positions."}, fct_run_touch},
    {{"ethernet", "LAN8720 cable/link + UDP echo at 192.168.88.210:5001; PC confirmation", true, 90000,
        "fct run ethernet", s_eth_prepare,
        "After UDP echo appears, send to board port 5001 within 30s and verify exact replies on PC; confirm when asked.",
        "Link negotiates, ping replies, UDP payloads echo unchanged; use fct net status for RX/TX counters."}, fct_run_ethernet},
    {{"ethernet-tx", "Continuous UDP broadcast to port 5002 every 1s; fct stop", true, 0,
        "fct run ethernet-tx", s_eth_prepare,
        "Capture the wired adapter in Wireshark (udp.dstport == 5002), or receive UDP on port 5002; fct stop ends the test.",
        "One 128-byte APOLLO-ETH-TX broadcast per second with increasing seq; stopping reports CANCELLED, not PASS."}, fct_run_ethernet_tx},
};

static fct_eeprom_read_t s_eeprom_read; /* EEPROM parameters copied for the current session. */
static osal_mutex_t s_lock;             /* Protect session state and results shared with the Shell. */
static osal_mq_t s_requests;            /* One int slot: nonnegative case index, or -1 for all. */
static bool s_initialized;             /* Control requests are accepted only after initialization. */
static fct_can_request_t s_can_request; /* CAN parameters copied for the current session. */
static bool s_busy;                    /* Set on admission; cleared after the whole session finishes. */
static bool s_cancel;                  /* Cooperative stop flag checked by the worker. */
static bool s_waiting;                 /* Accept a verdict only while a case awaits confirmation. */
static int s_confirmation;             /* 0=pending, 1=operator pass, -1=operator fail. */
static fct_result_t s_results[sizeof(s_cases) / sizeof(s_cases[0])]; /* Volatile RAM results. */
static void (*s_output)(const char *text); /* Optional log callback configured during initialization. */

/**
 * @brief Acquire the state mutex shared by control APIs and the worker.
 * @note No parameters or return value. Requires an initialized s_lock and thread
 *       context. Hold it only for state access or nonblocking queue operations,
 *       never across test execution or log output.
 */
static void fct_lock(void)
{
    (void) osal_mutex_lock(s_lock, OSAL_WAIT_FOREVER);
}
/**
 * @brief Release the state mutex so other threads can access session data.
 * @note No parameters or return value. The calling thread must own the mutex
 *       previously acquired through fct_lock().
 */
static void fct_unlock(void)
{
    (void) osal_mutex_unlock(s_lock);
}

/**
 * @brief Get the case count for Shell listings, result queries and dispatch loops.
 * @return Number of entries in s_cases.
 * @note No parameters or side effects. Reads constant data and is valid before initialization.
 */
size_t fct_count(void)
{
    return sizeof(s_cases) / sizeof(s_cases[0]);
}

/**
 * @brief Look up a case's identity, execution limits and operator instructions.
 * @param[in] index Registry index in the range 0 to fct_count()-1.
 * @return Pointer to constant registry data, or NULL if the index is out of range.
 * @note Requires no initialization or locking. The returned object has static
 *       lifetime and must not be modified or freed.
 */
const fct_case_info_t *fct_info(size_t index)
{
    return index < fct_count() ? &s_cases[index].info : NULL;
}

/**
 * @brief Convert a result state to the name printed in Shell logs.
 * @param[in] state State to convert.
 * @return Static read-only string, or "INVALID" for an unknown state value.
 * @note No side effects. Valid before initialization; the string must not be freed.
 */
const char *fct_state_name(fct_state_t state)
{
    static const char *const names[] = {"NOT_RUN", "RUNNING", "PASS", "FAIL", "SKIP", "CANCELLED"};
    return (unsigned int) state < sizeof(names) / sizeof(names[0]) ? names[state] : "INVALID";
}

/**
 * @brief Format a test log message and pass it to the configured output callback.
 * @param[in] format printf-style format string matching the variadic arguments.
 * @note No return value. Truncates text beyond 191 bytes and emits nothing without
 *       a callback. The callback runs synchronously and must consume or copy the
 *       stack-backed text before returning. Call outside the state mutex, from
 *       thread context supported by the callback, never from an ISR.
 */
void fct_output(const char *format, ...)
{
    char text[192];
    va_list args;
    va_start(args, format);
    (void) vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (s_output != NULL)
    {
        s_output(text);
    }
}

/**
 * @brief Copy a case result for Shell queries without exposing shared storage.
 * @param[in] index Case index.
 * @param[out] out Caller-owned result containing state, elapsed time and reason.
 * @return 0 on success; -EINVAL if uninitialized, out of range or out is NULL.
 * @note Reads under the mutex in thread context without changing case state.
 *       Queries are also allowed while tests are running.
 */
int fct_result(size_t index, fct_result_t *out)
{
    if (!s_initialized || index >= fct_count() || out == NULL)
    {
        return -EINVAL;
    }
    fct_lock();
    *out = s_results[index];
    fct_unlock();
    return 0;
}

/**
 * @brief Check for a queued, running or cleaning-up session, or an active I2C probe.
 * @return true while busy; false if idle or not yet initialized.
 * @note No parameters. Reads a snapshot in thread context; state can change after
 *       return. Admission still requires the locked check in fct_start_request().
 */
bool fct_busy(void)
{
    bool busy;
    if (!s_initialized)
    {
        return false;
    }
    fct_lock();
    busy = s_busy;
    fct_unlock();
    return busy;
}

/**
 * @brief Let a test check a stop request and its overall elapsed-time limit.
 * @param[in] context Non-NULL active case context with start time and timeout.
 * @return 0 to continue, -ECANCELED if stopped, or -ETIMEDOUT if expired.
 * @note Requires thread context. Cancellation takes precedence over timeout;
 *       timeout_ms=0 disables the time limit. The caller must still release its
 *       resources on error; this function neither aborts threads nor stops devices.
 */
int fct_checkpoint(const fct_context_t *context)
{
    bool cancel;
    fct_lock();
    cancel = s_cancel;
    fct_unlock();
    if (cancel)
    {
        return -ECANCELED;
    }
    return context->timeout_ms != 0U &&
                   (uint32_t) (osal_get_tick_ms() - context->started_ms) >= context->timeout_ms
               ? -ETIMEDOUT
               : 0;
}

/**
 * @brief Replace a long test sleep with periodic cancellation and deadline checks.
 * @param[in] context Non-NULL active case context.
 * @param[in] delay_ms Requested delay in milliseconds.
 * @return 0 after the delay, or the cancellation/timeout error from fct_checkpoint().
 * @note Sleeps in 10ms intervals in thread context, so the actual delay may exceed
 *       the request. Checks state even for delay_ms=0; unsuitable for precise
 *       hardware timing or ISR use.
 */
int fct_sleep(const fct_context_t *context, uint32_t delay_ms)
{
    uint32_t start_ms = osal_get_tick_ms();
    int result;
    do
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            return result;
        }
        if ((uint32_t) (osal_get_tick_ms() - start_ms) >= delay_ms)
        {
            return 0;
        }
        osal_delay_ms(10);
    } while (true);
}

/**
 * @brief Wait for the operator to enter fct confirm pass or fail for an interactive case.
 * @param[in] context Non-NULL active case context.
 * @return 0 for operator pass, -EIO for operator fail, or a cancellation/timeout error.
 * @note Polls with sleeps in the FCT worker. Clears old confirmation on entry and
 *       closes verdict acceptance on exit. The separate Shell thread calls
 *       fct_confirm(), so command processing remains available during the wait.
 */
int fct_wait_confirmation(const fct_context_t *context)
{
    int result;
    int confirmation;
    fct_lock();
    s_waiting = true;
    s_confirmation = 0;
    fct_unlock();
    fct_output("Observe hardware: fct confirm pass|fail (or fct stop)");
    do
    {
        result = fct_checkpoint(context);
        fct_lock();
        confirmation = s_confirmation;
        fct_unlock();
        if (result != 0 || confirmation != 0)
        {
            break;
        }
        osal_delay_ms(10);
    } while (true);
    fct_lock();
    s_waiting = false;
    fct_unlock();
    return result != 0 ? result : (confirmation > 0 ? 0 : -EIO);
}

/**
 * @brief Accept a Shell operator verdict for the case currently awaiting confirmation.
 * @param[in] passed true for operator pass, false for operator fail.
 * @return 0 if accepted, -EAGAIN before initialization, or -EINVAL if not waiting,
 *         already confirmed or cancelled.
 * @note Updates confirmation state in thread context. The worker publishes the
 *       final result; this function does not write the result table directly.
 */
int fct_confirm(bool passed)
{
    int result = 0;
    if (!s_initialized)
    {
        return -EAGAIN;
    }
    fct_lock();
    if (!s_waiting || s_confirmation != 0 || s_cancel)
    {
        result = -EINVAL;
    }
    else
    {
        s_confirmation = passed ? 1 : -1;
    }
    fct_unlock();
    return result;
}

/**
 * @brief Handle a Shell stop request by setting the session's cooperative cancel flag.
 * @return 0 if flagged, -EAGAIN before initialization, or -EALREADY if idle.
 * @note No parameters; thread context only. Success does not mean the test has
 *       exited or completed cleanup. Tests react at checkpoints, and s_busy is
 *       cleared only when session processing finishes.
 */
int fct_stop(void)
{
    int result = 0;
    if (!s_initialized)
    {
        return -EAGAIN;
    }
    fct_lock();
    if (!s_busy)
    {
        result = -EALREADY;
    }
    else
    {
        s_cancel = true;
    }
    fct_unlock();
    return result;
}

/**
 * @brief Admit a session for the ordinary, CAN and EEPROM submission APIs.
 * @param[in] id Case name or "all", represented by -1 in the queue.
 * @param[in] request Required CAN parameters for can-tx/can-rx; otherwise optional.
 * @param[in] eeprom Required read parameters for eeprom-read; otherwise optional.
 * @return 0 if queued, -EINVAL if incomplete or uninitialized, -ENOENT for an
 *         unknown case, -EBUSY for an existing session, or a nonblocking queue error.
 * @note Runs in the submitting thread without executing tests. Outer APIs validate
 *       parameter values; this function copies them, resets selected results and
 *       reserves the session. The queue holds only an index, while s_busy keeps
 *       parameter copies stable until the worker finishes.
 */
static int fct_start_request(const char *id, const fct_can_request_t *request, const fct_eeprom_read_t *eeprom)
{
    /* Default to all (-1); a named case replaces this with its nonnegative index. */
    int selected = -1;
    int result;
    if (!s_initialized || id == NULL)
    {
        return -EINVAL;
    }
    if ((strcmp(id, "can-tx") == 0 || strcmp(id, "can-rx") == 0) && request == NULL)
    {
        return -EINVAL;
    }
    if (strcmp(id, "eeprom-read") == 0 && eeprom == NULL)
    {
        return -EINVAL;
    }
    if (strcmp(id, "all") != 0)
    {
        for (size_t idx = 0; idx < fct_count(); idx++)
        {
            if (strcmp(id, s_cases[idx].info.id) == 0)
            {
                selected = (int) idx;
                break;
            }
        }
        if (selected < 0)
        {
            return -ENOENT;
        }
    }
    fct_lock();
    if (s_busy)
    {
        fct_unlock();
        return -EBUSY;
    }
    /* Reserve the session before copying parameters so another command cannot
     * overwrite request data that the worker has not consumed yet.
     */
    s_busy = true;
    s_cancel = false;
    s_waiting = false;
    if (request != NULL)
    {
        s_can_request = *request;
    }
    if (eeprom != NULL)
    {
        s_eeprom_read = *eeprom;
    }
    /* Reset selected results only; a named run preserves others, while all resets the table. */
    for (size_t idx = 0; idx < fct_count(); idx++)
    {
        if (selected < 0 || selected == (int) idx)
        {
            s_results[idx] = (fct_result_t){.state = FCT_NOT_RUN};
        }
    }
    result = osal_mq_send(s_requests, &selected, OSAL_NO_WAIT);
    if (result != 0)
    {
        s_busy = false;
    }
    fct_unlock();
    return result;
}

/**
 * @brief Handle fct run <id|all> for cases that need no extra structured parameters.
 * @param[in] id Case name or "all".
 * @return 0 if queued, or a negative admission error from fct_start_request().
 * @note Thread context only. Success means admission, not a passing test; query
 *       fct_result() for the outcome. External CAN and parameterized EEPROM reads
 *       require their dedicated submission APIs.
 */
int fct_start(const char *id)
{
    return fct_start_request(id, NULL, NULL);
}
/**
 * @brief Validate a parsed CAN request and select can-tx or can-rx from its operation.
 * @param[in] request Non-NULL request with operation, bitrate, frame and wait time.
 * @return 0 if queued, -EINVAL for invalid parameters, or another admission error.
 * @note Thread context only. Copies accepted parameters by value; the caller need
 *       not retain the request after return. Does not configure or operate CAN hardware.
 */
int fct_start_can(const fct_can_request_t *request)
{
    int result = fct_can_validate(request);
    if (result != 0)
    {
        return result;
    }
    return fct_start_request(request->operation == FCT_CAN_TX ? "can-tx" : "can-rx", request, NULL);
}

/**
 * @brief Validate an AT24C02 read range and submit eeprom-read to the worker.
 * @param[in] request Offset and nonzero length defining a range within 256 bytes.
 * @return 0 if queued, -EINVAL for a NULL request or invalid range, or an admission error.
 * @note Thread context only. Copies accepted parameters; the worker performs the I2C read.
 */
int fct_start_eeprom_read(const fct_eeprom_read_t *request)
{
    if (request == NULL || request->offset >= 256U || request->length == 0U || request->length > 256U - request->offset)
    {
        return -EINVAL;
    }
    return fct_start_request("eeprom-read", NULL, request);
}

/**
 * @brief Prepare a case context, manage display logging and publish the final result.
 * @param[in] index Validated registry index.
 * @param[in] batch true for all requests, which skip interactive cases.
 * @note No return value; called only by the single FCT worker. Maps handler results
 *       to s_results: 0 to PASS, -ECANCELED to CANCELLED, other errors including
 *       timeout to FAIL, and batch interactive cases to SKIP. Runs handlers without
 *       the state mutex so the Shell can query results or request cancellation.
 */
static void fct_execute(size_t index, bool batch)
{
    fct_context_t context = {.started_ms = osal_get_tick_ms(),
        .timeout_ms = s_cases[index].info.timeout_ms};
    fct_result_t outcome = {.state = FCT_RUNNING};
    int result;
    fct_lock();
    s_results[index] = outcome;
    context.can_request = s_can_request;
    context.eeprom_read = s_eeprom_read;
    fct_unlock();
    /* Suspend LCD log mirroring while a display test owns the framebuffer,
     * preventing log output from overwriting the pattern under observation.
     */
    bool owns_display = strcmp(s_cases[index].info.id, "touch") == 0 ||
                        strncmp(s_cases[index].info.id, "lvgl-", 5) == 0 ||
                        strcmp(s_cases[index].info.id, "lcd") == 0 ||
                        strcmp(s_cases[index].info.id, "lcd-dma2d") == 0 || strcmp(s_cases[index].info.id, "dma2d") == 0;
    if (owns_display)
    {
        support_lcd_log_suspend(true);
    }
    result = fct_checkpoint(&context);
    if (result == 0 && batch && s_cases[index].info.interactive)
    {
        outcome.state = FCT_SKIP;
        (void) snprintf(outcome.reason, sizeof(outcome.reason), "interactive; run individually");
    }
    else
    {
        if (result == 0)
        {
            fct_output("START %s: %s", s_cases[index].info.id, s_cases[index].info.description);
            fct_output("Command: %s", s_cases[index].info.command);
            fct_output("Prepare: %s", s_cases[index].info.prepare);
            fct_output("Action: %s", s_cases[index].info.action);
            fct_output("Expect: %s", s_cases[index].info.expect);
            /* Serial/LCD guidance time is outside the test's elapsed-time limit.
             * A stop received while printing must still prevent hardware access.
             */
            context.started_ms = osal_get_tick_ms();
            result = fct_checkpoint(&context);
            if (result == 0)
            {
                result = s_cases[index].run(&context);
            }
            if (result == 0)
            {
                result = fct_checkpoint(&context);
            }
        }
        outcome.state = result == 0 ? FCT_PASS : (result == -ECANCELED ? FCT_CANCELLED : FCT_FAIL);
        if (result != 0)
        {
            if (context.failure_reason[0] != '\0')
            {
                (void) snprintf(outcome.reason, sizeof(outcome.reason), "%s", context.failure_reason);
            }
            else
            {
                (void) snprintf(outcome.reason, sizeof(outcome.reason), "%s (error %d)",
                    result == -ECANCELED ? "cancelled" : (result == -ETIMEDOUT ? "timeout" : "test failed"), result);
            }
        }
        else
        {
            (void) snprintf(outcome.reason, sizeof(outcome.reason), "%s", context.reason);
        }
    }
    outcome.elapsed_ms = osal_get_tick_ms() - context.started_ms;
    fct_lock();
    s_results[index] = outcome;
    fct_unlock();
    fct_output("%s %s: %s", s_cases[index].info.id, fct_state_name(outcome.state), outcome.reason);
    if (owns_display)
    {
        support_lcd_log_suspend(false);
    }
}

/**
 * @brief Receive one queued request and process its session; also used by host tests.
 * @param[in] timeout_ms Queue wait limit in milliseconds, or OSAL_WAIT_FOREVER.
 * @return 0 after dispatch completes even if a case fails, or a queue receive error.
 * @note Single consumer only. Executes one case or the all traversal, then releases
 *       the busy state. timeout_ms limits queue waiting, not session execution time.
 */
int fct_process_next(uint32_t timeout_ms)
{
    int selected;
    int result = osal_mq_recv(s_requests, &selected, timeout_ms);
    if (result != 0)
    {
        return result;
    }
    for (size_t idx = 0; idx < fct_count(); idx++)
    {
        if (selected < 0 || selected == (int) idx)
        {
            fct_execute(idx, selected < 0);
        }
    }
    fct_lock();
    s_busy = false;
    s_waiting = false;
    fct_unlock();
    return 0;
}

/**
 * @brief Run the FCT worker loop, receiving and executing sessions serially.
 * @param[in] arg Unused OSAL thread entry argument.
 * @note No return value; normally never exits. Blocks on the queue when idle.
 *       The Shell submits and controls requests; this thread runs tests and cleanup.
 */
static void fct_worker(void *arg)
{
    (void) arg;
    while (true)
    {
        (void) fct_process_next(OSAL_WAIT_FOREVER);
    }
}

/**
 * @brief Create the state mutex, one-slot queue and FCT worker during main() startup.
 * @param[in] output Optional log callback; text is valid only during the callback.
 * @return 0 on success, -EALREADY if initialized, or an OSAL creation error.
 * @note Call from a single startup thread. Releases synchronization resources
 *       created by a failed attempt. Accepts commands after success but starts no
 *       tests automatically. The callback must consume text synchronously in thread context.
 */
int fct_init(void (*output)(const char *text))
{
    const osal_task_attr_t task = {.name = "fct", .entry = fct_worker, .stack_size = 4096, .prio = 16};
    int result;
    if (s_initialized)
    {
        return -EALREADY;
    }
    result = osal_mutex_create(&s_lock);
    if (result != 0)
    {
        return result;
    }
    result = osal_mq_create(&s_requests, sizeof(int), 1);
    if (result != 0)
    {
        (void) osal_mutex_destroy(s_lock);
        return result;
    }
    s_output = output;
    result = osal_task_create(&task);
    if (result != 0)
    {
        (void) osal_mq_destroy(s_requests);
        (void) osal_mutex_destroy(s_lock);
        return result;
    }
    s_initialized = true;
    return 0;
}

/**
 * @brief Probe one 7-bit address synchronously for the fct i2c probe command.
 * @param[in] address Nonreserved address in the range 0x08..0x77.
 * @return 0 for ACK, -EINVAL if uninitialized or invalid, -EBUSY during a session,
 *         -ENODEV without a bus, or an I2C transfer error.
 * @note Executes in the caller's thread without queueing. Reserves s_busy to
 *       exclude test sessions. An ACK proves address response, not device functionality.
 */
int fct_i2c_probe(uint16_t address)
{
    int result;
    hal_i2c_bus_t bus;
    hal_i2c_msg_t message = {.addr = address, .flags = HAL_I2C_WR};
    if (!s_initialized || address < 0x08U || address > 0x77U)
    {
        return -EINVAL;
    }
    /* Keep the busy reservation throughout the probe without holding the mutex across I2C. */
    fct_lock();
    if (s_busy)
    {
        fct_unlock();
        return -EBUSY;
    }
    s_busy = true;
    fct_unlock();
    bus = hal_i2c_get_bus(support_test_i2c_name());
    result = bus == NULL ? -ENODEV : hal_i2c_transfer(bus, &message, 1);
    fct_lock();
    s_busy = false;
    fct_unlock();
    return result;
}
