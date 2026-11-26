/** @file ethernet_test.c @brief Cable-required LAN8720 status and bounded UDP echo. */
#include <errno.h>
#include <stdio.h>
#include "lwip/api.h"
#include "lwip/ip_addr.h"
#include "fct/fct_internal.h"
#include "support/ethernet.h"
#include "osal/osal.h"

/**
 * @brief Bring up LAN8720, echo UDP traffic and ask the PC operator to confirm payloads.
 * @param[in,out] context Worker case context for cancellation, deadline and result text.
 * @return 0 after traffic and operator confirmation, or a link, stack or test error.
 * @note Waits up to 10s for link and 30s for a first packet, then echoes for 5s.
 *       Owns and deletes its netconn; the shared Ethernet service remains available.
 */
int fct_run_ethernet(fct_context_t *context)
{
    int result = support_eth_start();
    support_eth_status_t status;
    (void) support_eth_status(&status);
    fct_output("LAN8720 ID=%04x:%04x MAC=%02x:%02x:%02x:%02x:%02x:%02x init=%d",
        status.phy_id1, status.phy_id2, status.mac[0], status.mac[1], status.mac[2],
        status.mac[3], status.mac[4], status.mac[5], result);
    if (result != 0)
    {
        fct_output("ETH fault=%d HAL=0x%x DMA=0x%x; inspect PCF8574@0x20/P7 and RMII clock/pins",
            status.fault, status.hal_error, status.dma_error);
        return result;
    }
    fct_output("Cable required: waiting up to 10 seconds for auto-negotiation");
    for (unsigned int i = 0; i < 100U; i++)
    {
        result = fct_sleep(context, 100);
        if (result != 0)
        {
            return result;
        }
        (void) support_eth_status(&status);
        if (status.fault != 0)
        {
            return status.fault;
        }
        if (status.link_up)
        {
            break;
        }
    }
    if (!status.link_up)
    {
        return -ENOLINK;
    }
    fct_output("Link %u Mbps %s duplex; IP " SUPPORT_ETH_IP "/24 gateway none",
        status.speed_mbps, status.full_duplex ? "full" : "half");
    struct netconn *socket = netconn_new(NETCONN_UDP);
    if (socket == NULL)
    {
        return -ENOMEM;
    }
    ip_addr_t local;
    (void) ipaddr_aton(SUPPORT_ETH_IP, &local);
    err_t error = netconn_bind(socket, &local, SUPPORT_ETH_UDP_PORT);
    if (error != ERR_OK)
    {
        netconn_delete(socket);
        return -EIO;
    }
    /* Bound each blocking receive so an idle peer cannot prevent stop/deadline checks. */
    netconn_set_recvtimeout(socket, 100);
    fct_output("UDP echo " SUPPORT_ETH_IP ":%u; send within 30s; echo continues 5s after first packet",
        SUPPORT_ETH_UDP_PORT);
    fct_output("PC: set same subnet e.g. 192.168.88.10/24; ping " SUPPORT_ETH_IP);
    uint32_t start = osal_get_tick_ms();
    uint32_t first = 0, echoed = 0;
    while (echoed == 0U ? (uint32_t) (osal_get_tick_ms() - start) < 30000U : (uint32_t) (osal_get_tick_ms() - first) < 5000U)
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
        struct netbuf *buffer = NULL;
        error = netconn_recv(socket, &buffer);
        if (error != ERR_TIMEOUT && error != ERR_OK)
        {
            result = -EIO;
            break;
        }
        if (error == ERR_OK)
        {
            if (buffer == NULL)
            {
                result = -EIO;
                break;
            }
            if (netconn_sendto(socket, buffer, netbuf_fromaddr(buffer), netbuf_fromport(buffer)) != ERR_OK)
            {
                netbuf_delete(buffer);
                result = -EIO;
                break;
            }
            netbuf_delete(buffer);
            if (echoed == 0U)
            {
                first = osal_get_tick_ms();
            }
            echoed++;
        }
        if (echoed != 0U && (uint32_t) (osal_get_tick_ms() - first) >= 5000U)
        {
            break;
        }
    }
    netconn_delete(socket);
    if (result == 0 && echoed == 0U)
    {
        result = -ETIMEDOUT;
    }
    if (result == 0)
    {
        fct_output("UDP echoed %u packets. Confirm exact payload on PC, then fct confirm pass|fail", echoed);
        result = fct_wait_confirmation(context);
    }
    (void) snprintf(context->reason, sizeof(context->reason), "LAN8720 link and %u UDP echoes; PC payload confirmed", echoed);
    return result;
}
