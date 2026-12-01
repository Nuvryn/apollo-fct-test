/** @file ethernet_backend_tests.c @brief Real adapter + real lwIP, emulated MAC/PHY. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>
#include <stdlib.h>
#include "../backends/support/zephyr/ethernet_lwip.c"

static char s_trace[16384];
static size_t s_trace_length;
static uint32_t s_rx_error;
static struct shell s_shell;
const struct shell *shell_backend_uart_get_ptr(void) { return &s_shell; }
void shell_print(const struct shell *shell, const char *format, ...)
{
    assert(shell == &s_shell);
    va_list args; va_start(args, format);
    int written = vsnprintf(s_trace + s_trace_length, sizeof(s_trace) - s_trace_length, format, args);
    va_end(args);
    assert(written >= 0 && (size_t)written + s_trace_length + 1 < sizeof(s_trace));
    s_trace_length += (size_t)written; s_trace[s_trace_length++] = '\n'; s_trace[s_trace_length] = 0;
}
static atomic_bool s_stack_ready;
static bool s_gpio_ready = true, s_bad_phy, s_reset_stuck, s_tx_fail;
static unsigned int s_resets, s_tx_calls, s_tx_releases, s_pins;
static uint32_t s_resolved = 0x1018;
static uint32_t s_bsr = 4;
static uint32_t s_phy_control;
static int64_t s_now;
static void *s_received;
static uint8_t s_payload[100];
static ETH_MACConfigTypeDef s_config;
static bool s_no_loop_reply, s_corrupt_loop_reply;
int k_mutex_lock(struct k_mutex *mutex, int timeout) { (void) timeout; return pthread_mutex_lock(&mutex->native); }
int k_mutex_unlock(struct k_mutex *mutex) { return pthread_mutex_unlock(&mutex->native); }
void k_sem_reset(struct k_sem *sem) { pthread_mutex_lock(&sem->lock); sem->count = 0; pthread_mutex_unlock(&sem->lock); }
void k_sem_give(struct k_sem *sem) { pthread_mutex_lock(&sem->lock); sem->count++; pthread_cond_signal(&sem->changed); pthread_mutex_unlock(&sem->lock); }
int k_sem_take(struct k_sem *sem, int timeout)
{
    struct timespec until; timespec_get(&until, TIME_UTC); until.tv_sec += 3;
    pthread_mutex_lock(&sem->lock);
    while (sem->count == 0)
    {
        int result = timeout == K_FOREVER ? pthread_cond_wait(&sem->changed, &sem->lock) :
            pthread_cond_timedwait(&sem->changed, &sem->lock, &until);
        if (result != 0) { pthread_mutex_unlock(&sem->lock); return -ETIMEDOUT; }
    }
    sem->count--; pthread_mutex_unlock(&sem->lock); return 0;
}
int64_t k_uptime_get(void) { return s_now; }
void k_sleep(int ms) { s_now += ms; }
bool support_network_is_ready(void) { return atomic_load(&s_stack_ready); }
bool gpio_is_ready_dt(const struct gpio_dt_spec *spec) { assert(spec->pin == 7); return s_gpio_ready; }
int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, int flags) { assert(spec->pin == 7 && flags == GPIO_OUTPUT_ACTIVE); return 0; }
int gpio_pin_set_dt(const struct gpio_dt_spec *spec, int value) { assert(spec->pin == 7 && value == 0); return 0; }
void test_eth_reset(void) { s_resets++; }
void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *pins)
{
    assert(pins->Alternate == 11 && pins->Pull == 0);
    if (port == GPIOA) { assert(pins->Pin == (GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7)); }
    else if (port == GPIOB) { assert(pins->Pin == GPIO_PIN_11); }
    else if (port == GPIOC) { assert(pins->Pin == (GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5)); }
    else { assert(port == GPIOG && pins->Pin == (GPIO_PIN_13 | GPIO_PIN_14)); }
    s_pins++;
}
uint32_t HAL_GetUIDw0(void) { return 0x12345678; }
uint32_t HAL_GetUIDw1(void) { return 0x87654321; }
uint32_t HAL_GetUIDw2(void) { return 0x22334455; }
uint32_t HAL_ETH_GetError(ETH_HandleTypeDef *handle) { (void)handle; return 0x11; }
uint32_t HAL_ETH_GetDMAError(ETH_HandleTypeDef *handle) { (void)handle; return 0x22; }
HAL_StatusTypeDef HAL_ETH_Init(ETH_HandleTypeDef *handle)
{
    assert(handle->Init.MediaInterface == HAL_ETH_RMII_MODE && handle->Init.RxBuffLen == 1536);
    assert((uintptr_t) handle->Init.RxDesc % 32U == 0 && (uintptr_t) handle->Init.TxDesc % 32U == 0);
    HAL_ETH_MspInit(handle); return HAL_OK;
}
HAL_StatusTypeDef HAL_ETH_SetMACFilterConfig(ETH_HandleTypeDef *handle, const ETH_MACFilterConfigTypeDef *filter)
{
    (void)handle;
    assert(filter->PromiscuousMode == ENABLE && filter->ReceiveAllMode == ENABLE);
    assert(filter->PassAllMulticast == ENABLE && filter->BroadcastFilter == DISABLE);
    return HAL_OK;
}
HAL_StatusTypeDef HAL_ETH_GetRxDataErrorCode(const ETH_HandleTypeDef *handle, uint32_t *errors)
{ (void)handle; *errors = s_rx_error; return HAL_OK; }
void HAL_ETH_SetMDIOClockRange(ETH_HandleTypeDef *handle) { (void)handle; }
HAL_StatusTypeDef HAL_ETH_ReadPHYRegister(ETH_HandleTypeDef *handle, uint32_t address, uint32_t reg, uint32_t *value)
{
    (void) handle; assert(address == 0);
    switch (reg)
    {
        case 0: *value = s_reset_stuck ? 0x8000 : s_phy_control; break;
        case 1: *value = s_bsr; break;
        case 2: *value = s_bad_phy ? 0xffff : 7; break;
        case 3: *value = 0xc0f1; break;
        default: assert(reg == 31); *value = s_resolved; break;
    }
    return HAL_OK;
}
HAL_StatusTypeDef HAL_ETH_WritePHYRegister(ETH_HandleTypeDef *handle, uint32_t address, uint32_t reg, uint32_t value)
{ (void)handle; assert(address == 0 && reg == 0 && (value == 0x8000 || value == 0x1200 || value == 0x6100)); s_phy_control = value == 0x8000 ? 0 : value; return HAL_OK; }
void HAL_ETH_GetMACConfig(ETH_HandleTypeDef *handle, ETH_MACConfigTypeDef *config) { (void)handle; *config = s_config; }
HAL_StatusTypeDef HAL_ETH_SetMACConfig(ETH_HandleTypeDef *handle, ETH_MACConfigTypeDef *config)
{ (void)handle; assert((config->Speed == 10 || config->Speed == 100) && config->ChecksumOffload == DISABLE); assert(config->ForwardRxErrorPacket == ENABLE && config->ForwardRxUndersizedGoodPacket == ENABLE && config->DropTCPIPChecksumErrorPacket == DISABLE); s_config = *config; return HAL_OK; }
HAL_StatusTypeDef HAL_ETH_Start(ETH_HandleTypeDef *handle) { (void)handle; return HAL_OK; }
HAL_StatusTypeDef HAL_ETH_Stop(ETH_HandleTypeDef *handle) { (void)handle; return HAL_OK; }
HAL_StatusTypeDef HAL_ETH_ReadData(ETH_HandleTypeDef *handle, void **data)
{ (void)handle; if (s_received == NULL) { return HAL_ERROR; } *data = s_received; s_received = NULL; return HAL_OK; }
HAL_StatusTypeDef HAL_ETH_Transmit(ETH_HandleTypeDef *handle, ETH_TxPacketConfigTypeDef *config, uint32_t timeout)
{
    (void)handle; assert(timeout == 50 && config->ChecksumCtrl == ETH_CHECKSUM_DISABLE);
    assert(config->Length == 100 && config->TxBuffer->len == 100 && config->pData == s_tx);
    if (s_config.LoopbackMode == ENABLE || s_phy_control == 0x6100)
    {
        if (!s_no_loop_reply)
        {
            uint8_t *buffer;
            HAL_ETH_RxAllocateCallback(&buffer); assert(buffer != NULL);
            memcpy(buffer, config->TxBuffer->buffer, 100);
            if (s_corrupt_loop_reply) { buffer[20] ^= 1U; }
            void *head = NULL, *end = NULL;
            HAL_ETH_RxLinkCallback(&head, &end, buffer, 100);
            s_received = head;
        }
    }
    else { assert(memcmp(config->TxBuffer->buffer, s_payload, 100) == 0); }
    s_tx_calls++; return s_tx_fail ? HAL_ERROR : HAL_OK;
}
HAL_StatusTypeDef HAL_ETH_ReleaseTxPacket(ETH_HandleTypeDef *handle) { (void)handle; s_tx_releases++; return HAL_OK; }
static void core_ready(void *arg) { k_sem_give(arg); }
int main(void)
{
    (void)ethernet_service; /* Thread is intentionally not started by the shim. */
    assert(support_eth_start() == -EAGAIN);
    K_SEM_DEFINE(ready, 0, 1);
    tcpip_init(core_ready, &ready); assert(k_sem_take(&ready, 2000) == 0);
    atomic_store(&s_stack_ready, true);
    s_gpio_ready = false; assert(support_eth_start() == -ENODEV);
    s_gpio_ready = true; s_bad_phy = true; assert(support_eth_start() == -ENODEV);
    s_bad_phy = false; s_reset_stuck = true; assert(support_eth_start() == -ETIMEDOUT);
    s_reset_stuck = false; assert(support_eth_start() == 0 && s_pins == 12U);
    assert(s_status.initialized && s_status.mac[0] == 2 && s_netif.input == tcpip_input);
    assert(support_eth_start() == 0);
    poll_link(); assert(s_status.link_up && s_status.speed_mbps == 100 && s_status.full_duplex);
    s_bsr = 0; poll_link(); assert(!s_status.link_up && !s_mac_started);
    const uint32_t modes[] = {0x1004, 0x1014, 0x1008, 0x1018};
    for (unsigned int i = 0; i < 4; i++)
    {
        s_bsr = 4; s_resolved = modes[i]; poll_link();
        assert(s_status.link_up && s_status.speed_mbps == (i < 2 ? 10 : 100));
        assert(s_status.full_duplex == ((i & 1U) != 0U));
    }
    uint8_t *buffers[8], *extra;
    for (unsigned int i = 0; i < 8; i++) { HAL_ETH_RxAllocateCallback(&buffers[i]); assert(buffers[i] != NULL); }
    HAL_ETH_RxAllocateCallback(&extra); assert(extra == NULL);
    for (unsigned int i = 0; i < 100; i++) { s_payload[i] = (uint8_t)(i ^ 0xa7U); }
    memcpy(buffers[0], s_payload, 40); memcpy(buffers[1], s_payload + 40, 60);
    void *head = NULL, *end = NULL;
    HAL_ETH_RxLinkCallback(&head, &end, buffers[0], 40); HAL_ETH_RxLinkCallback(&head, &end, buffers[1], 60);
    s_received = head;
    struct pbuf *packet = receive_packet(); assert(packet != NULL && packet->tot_len == 100);
    memset(buffers[0], 0, 40); /* DMA storage may now be reused without corrupting pbuf. */
    uint8_t received[100]; assert(pbuf_copy_partial(packet, received, 100, 0) == 100);
    assert(memcmp(received, s_payload, 100) == 0 && !s_nodes[0].used && !s_nodes[1].used && s_nodes[2].used);
    trace_rx_packet(packet, 0);
    assert(s_trace_length == 0);
    support_eth_status_t initial_status;
    assert(support_eth_status(&initial_status) == 0 && !initial_status.rx_log_enabled);
    support_eth_set_rx_log(true);
    trace_rx_packet(packet, 0);
    assert(strstr(s_trace, "ETH RX len=100") && strstr(s_trace, "type=0x") && strstr(s_trace, "ETH RX 0060:"));
    size_t logged = s_trace_length;
    support_eth_set_rx_log(false); trace_rx_packet(packet, 0); assert(s_trace_length == logged);
    support_eth_set_rx_log(true);
    pbuf_free(packet);
    uint8_t *bad_buffer; HAL_ETH_RxAllocateCallback(&bad_buffer); assert(bad_buffer != NULL);
    memcpy(bad_buffer, s_payload, 100); head = NULL; end = NULL;
    HAL_ETH_RxLinkCallback(&head, &end, bad_buffer, 100); s_received = head; s_rx_error = 0x01008000;
    packet = receive_packet(); assert(packet != NULL && s_status.rx_error_packets == 1);
    assert(s_status.rx_packets == 1 && s_status.last_rx_error == s_rx_error);
    trace_rx_packet(packet, s_rx_error); assert(strstr(s_trace, "action=dump then drop"));
    pbuf_free(packet); s_rx_error = 0;
    packet = pbuf_alloc(PBUF_RAW, 7, PBUF_RAM); assert(packet != NULL);
    pbuf_take(packet, "1234567", 7); trace_rx_packet(packet, 0); pbuf_free(packet);
    assert(strstr(s_trace, "ETH RX len=7") && strstr(s_trace, "31 32 33 34 35 36 37"));
    s_test_eth_regs.MMCRCRCEPR = 2; trace_rx_hardware(); assert(strstr(s_trace, "ETH RX HW CRC=2"));
    assert(support_eth_mac_loopback() == 0 && s_config.LoopbackMode == DISABLE);
    s_no_loop_reply = true;
    assert(support_eth_mac_loopback() == -ETIMEDOUT && s_config.LoopbackMode == DISABLE);
    s_no_loop_reply = false; s_corrupt_loop_reply = true;
    assert(support_eth_mac_loopback() == -ETIMEDOUT && s_config.LoopbackMode == DISABLE);
    s_corrupt_loop_reply = false;
    s_rx_error = 0x01008000;
    assert(support_eth_mac_loopback() == -ETIMEDOUT && s_config.LoopbackMode == DISABLE);
    s_rx_error = 0;
    assert(support_eth_phy_loopback() == 0 && s_config.LoopbackMode == DISABLE && s_phy_control == 0x1200);
    poll_link(); assert(s_status.link_up);
    s_no_loop_reply = true;
    assert(support_eth_phy_loopback() == -ETIMEDOUT && s_phy_control == 0x1200);
    poll_link(); s_no_loop_reply = false;
    s_tx_calls = 0; s_tx_releases = 0;
    struct pbuf *first = pbuf_alloc(PBUF_RAW, 40, PBUF_RAM), *last = pbuf_alloc(PBUF_RAW, 60, PBUF_RAM);
    assert(first && last); pbuf_take(first, s_payload, 40); pbuf_take(last, s_payload + 40, 60); pbuf_cat(first, last);
    assert(ethernet_output(&s_netif, first) == ERR_OK && s_tx_calls == 1 && s_tx_releases == 1);
    s_tx_fail = true; unsigned int resets = s_resets;
    assert(ethernet_output(&s_netif, first) == ERR_IF && s_resets == resets + 1);
    assert(ethernet_output(&s_netif, first) == ERR_IF && s_tx_calls == 2);
    assert(support_eth_start() == -EIO && !s_mac_started);
    pbuf_free(first);
    support_eth_status_t status; assert(support_eth_status(&status) == 0 && status.tx_errors == 1 && status.rx_packets == 4);
    puts("PASS: PHY/reset/link, copy ownership, pbuf chains, timeout quarantine and real lwIP netif");
    return 0;
}

uint32_t lwip_port_random(void) { return (uint32_t) rand(); }
void lwip_port_diag(const char *format, ...)
{
    va_list args; va_start(args, format); vfprintf(stderr, format, args); va_end(args);
}
void lwip_port_assert(const char *message, const char *file, int line)
{
    fprintf(stderr, "lwIP assert: %s at %s:%d\n", message, file, line); abort();
}
