/** @file ethernet_tx_tests.c @brief Broadcast scheduling, cancellation and cleanup. */
#include <assert.h>
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include "lwip/api.h"
#include "fct/fct_internal.h"
#include "support/ethernet.h"
static struct netconn connection;
static struct netbuf buffer;
static char payload[128];
static uint32_t now;
static unsigned int sent, freed, closed;
static int send_failure, allocation_failure, link_failure;
const ip_addr_t ip_addr_broadcast = { .addr = 0xffffffffU };
int support_eth_start(void) { return 0; }
int support_eth_status(support_eth_status_t *status)
{
    *status = (support_eth_status_t){ .initialized = true, .link_up = !(link_failure && sent != 0) };
    return 0;
}
void fct_output(const char *format, ...) { (void)format; }
int fct_checkpoint(const fct_context_t *context) { (void)context; return sent >= 3 ? -ECANCELED : 0; }
int fct_sleep(const fct_context_t *context, uint32_t delay)
{ assert(delay == 1000); now += delay; return fct_checkpoint(context); }
uint32_t osal_get_tick_ms(void) { return now; }
int ip4addr_aton(const char *text, ip4_addr_t *address)
{ assert(strcmp(text, SUPPORT_ETH_IP) == 0); address->addr = 1; return 1; }
struct netconn *netconn_new_with_proto_and_callback(enum netconn_type type, u8_t proto, netconn_callback callback)
{ assert(type == NETCONN_UDP && proto == 0 && callback == NULL); return &connection; }
err_t netconn_bind(struct netconn *conn, const ip_addr_t *address, u16_t port)
{ assert(conn == &connection && address->addr == 1 && port == 5001); return ERR_OK; }
err_t netconn_delete(struct netconn *conn) { assert(conn == &connection); closed++; return ERR_OK; }
struct netbuf *netbuf_new(void) { return &buffer; }
void *netbuf_alloc(struct netbuf *buf, u16_t size)
{ assert(buf == &buffer && size == 128); return allocation_failure ? NULL : payload; }
void netbuf_delete(struct netbuf *buf) { assert(buf == &buffer); freed++; }
err_t netconn_sendto(struct netconn *conn, struct netbuf *buf, const ip_addr_t *address, u16_t port)
{
    assert(conn == &connection && buf == &buffer && address->addr == 0xffffffffU && port == 5002);
    assert(now == sent * 1000U);
    char prefix[64]; snprintf(prefix, sizeof(prefix), "APOLLO-ETH-TX seq=%u ", sent + 1);
    assert(strncmp(payload, prefix, strlen(prefix)) == 0);
    sent++;
    return send_failure ? ERR_IF : ERR_OK;
}
static void reset(void)
{ now = sent = freed = closed = 0; send_failure = allocation_failure = link_failure = 0; }
int main(void)
{
    fct_context_t context = {0};
    reset(); assert(fct_run_ethernet_tx(&context) == -ECANCELED);
    assert(sent == 3 && freed == 3 && closed == 1);
    reset(); send_failure = 1; assert(fct_run_ethernet_tx(&context) == -EIO);
    assert(sent == 1 && freed == 1 && closed == 1);
    reset(); allocation_failure = 1; assert(fct_run_ethernet_tx(&context) == -ENOMEM);
    assert(sent == 0 && freed == 1 && closed == 1);
    reset(); link_failure = 1; assert(fct_run_ethernet_tx(&context) == -ENOLINK);
    assert(sent == 1 && freed == 1 && closed == 1);
    puts("PASS: broadcast without ARP, sequence/cadence, cancellation and failure cleanup");
    return 0;
}
