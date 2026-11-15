/** @file osal_queue_result_tests.c @brief Zephyr queue error contract regression. */
#include <assert.h>
#include "backends/osal/zephyr/osal_queue_result.h"
#include "osal/osal.h"
int main(void)
{
    assert(osal_queue_result(-ENOMSG) == OSAL_ERR_TIMEOUT);
    assert(osal_queue_result(-EAGAIN) == OSAL_ERR_TIMEOUT);
    assert(osal_queue_result(-EBUSY) == OSAL_ERR_TIMEOUT);
    assert(osal_queue_result(0) == 0);
    assert(osal_queue_result(-EINVAL) == -EINVAL);
    assert(osal_queue_result(-ENOMEM) == -ENOMEM);
    return 0;
}
