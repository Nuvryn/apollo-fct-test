/** @file ethernet_tx_test.c @brief Continuous UDP broadcast for wire capture. */
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "lwip/api.h"
#include "lwip/ip_addr.h"
#include "fct/fct_internal.h"
#include "support/ethernet.h"
#include "osal/osal.h"

/**
 * @brief Emit a numbered 128-byte UDP broadcast every second for external packet capture.
 * @param[in,out] context Worker case context for stop checks and the submission count.
 * @return A cancellation, link or stack error when the continuous diagnostic ends.
 * @note No normal timed completion: the operator uses fct stop. Successful
 *       netconn_sendto() calls count submissions, not packets verified at the PC.
 */
int fct_run_ethernet_tx(fct_context_t *context)
{
    int result = support_eth_start();
    if (result != 0)
    {
        return result;
    }
    support_eth_status_t status;
    fct_output("ETH TX: waiting up to 10s for link");
    for (unsigned int i = 0; i < 100U; i++)
    {
        (void) support_eth_status(&status);
        if (status.fault != 0)
        {
            return status.fault;
        }
        if (status.link_up)
        {
            break;
        }
        result = fct_sleep(context, 100);
        if (result != 0)
        {
            return result;
        }
    }
    (void) support_eth_status(&status);
    if (!status.link_up)
    {
        return -ENOLINK;
    }
    struct netconn *socket = netconn_new(NETCONN_UDP);
    if (socket == NULL)
    {
        return -ENOMEM;
    }
    ip_addr_t local;
    if (!ipaddr_aton(SUPPORT_ETH_IP, &local))
    {
        netconn_delete(socket);
        return -EINVAL;
    }
    if (netconn_bind(socket, &local, SUPPORT_ETH_UDP_PORT) != ERR_OK)
    {
        netconn_delete(socket);
        return -EIO;
    }
    fct_output("ETH TX: " SUPPORT_ETH_IP ":%u -> 255.255.255.255:%u; 128 bytes every 1s",
        SUPPORT_ETH_UDP_PORT, SUPPORT_ETH_TX_PORT);
    fct_output("No ARP reply required. Wireshark: udp.dstport == 5002; fct stop to end");
    uint32_t sequence = 0;
    for (;;)
    {
        result = fct_checkpoint(context);
        if (result != 0)
        {
            break;
        }
        (void) support_eth_status(&status);
        if (status.fault != 0 || !status.link_up)
        {
            result = status.fault != 0 ? status.fault : -ENOLINK;
            break;
        }
        struct netbuf *buffer = netbuf_new();
        if (buffer == NULL)
        {
            result = -ENOMEM;
            break;
        }
        void *payload = netbuf_alloc(buffer, 128);
        if (payload == NULL)
        {
            netbuf_delete(buffer);
            result = -ENOMEM;
            break;
        }
        memset(payload, 0, 128);
        (void) snprintf(payload, 128, "APOLLO-ETH-TX seq=%lu uptime_ms=%lu",
            (unsigned long) (sequence + 1U), (unsigned long) osal_get_tick_ms());
        /* Limited broadcast avoids waiting for peer ARP; release each netbuf after
         * the synchronous send call, including when it reports an error.
         */
        err_t error = netconn_sendto(socket, buffer, IP_ADDR_BROADCAST, SUPPORT_ETH_TX_PORT);
        netbuf_delete(buffer);
        if (error != ERR_OK)
        {
            result = -EIO;
            break;
        }
        sequence++;
        fct_output("ETH TX submitted seq=%lu; verify packet on PC", (unsigned long) sequence);
        result = fct_sleep(context, 1000);
        if (result != 0)
        {
            break;
        }
    }
    netconn_delete(socket);
    (void) snprintf(context->reason, sizeof(context->reason), "TX diagnostic: %lu submitted; PC capture required",
        (unsigned long) sequence);
    fct_output("ETH TX ended: %lu submitted, result=%d", (unsigned long) sequence, result);
    return result;
}
