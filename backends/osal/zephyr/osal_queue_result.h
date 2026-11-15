/** @file osal_queue_result.h @brief Translate Zephyr message queue wait results. */
#ifndef APOLLO_OSAL_QUEUE_RESULT_H
#define APOLLO_OSAL_QUEUE_RESULT_H
#include <errno.h>

static inline int osal_queue_result(int result)
{
    /* k_msgq_get/put return ENOMSG for K_NO_WAIT empty/full (or purge).
     * The OSAL queue contract exposes unavailable messages/slots as timeout. */
    return (result == -ENOMSG || result == -EAGAIN || result == -EBUSY)
        ? -ETIMEDOUT : result;
}
#endif
