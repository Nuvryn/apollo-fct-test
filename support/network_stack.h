/** @file network_stack.h @brief Protocol-stack bring-up, without PHY claims. */
#ifndef SUPPORT_NETWORK_STACK_H
#define SUPPORT_NETWORK_STACK_H
#include <stdint.h>
#include <stdbool.h>

/**
 * @brief Start the lwIP core once and wait up to two seconds for its ready callback.
 * @return 0 when ready, -EALREADY if already started, or a semaphore/wait error.
 * @note No parameters. Startup-thread use; failure is not restartable. A timeout
 *       can still be followed by a late successful callback; no PHY is configured here.
 */
int support_network_init(void);
/**
 * @brief Check whether the asynchronous lwIP initialization callback has completed.
 * @return Readiness snapshot; no parameters or hardware side effects.
 */
bool support_network_is_ready(void);
/**
 * @brief Send a known UDP/IPv4 payload over loopback and verify the received bytes.
 * @param[in] timeout_ms Receive timeout in 1..2000 milliseconds.
 * @return 0 for matching data, -EAGAIN before readiness, or a validation/stack error.
 * @note One thread caller at a time. Owns and releases temporary netconns/netbufs;
 *       no physical MAC, PHY or network cable is exercised.
 */
int support_network_selftest(uint32_t timeout_ms);
#endif
