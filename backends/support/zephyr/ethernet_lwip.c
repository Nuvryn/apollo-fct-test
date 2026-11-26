/** @file ethernet_lwip.c @brief Explicit LAN8720 bring-up; Zephyr scheduling + lwIP only. */
#include <errno.h>
#include <string.h>
#include <stdio.h>
#include <zephyr/shell/shell.h>
#include <zephyr/shell/shell_uart.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/atomic.h>
#include <stm32h7xx_hal.h>
#include "lwip/netif.h"
#include "lwip/tcpip.h"
#include "lwip/etharp.h"
#include "support/network_stack.h"
#include "support/ethernet.h"

#define ETH_FRAME_SIZE 1536U
#define ETH_RX_POOL 8U
/* No hardcoded array addresses; the linker owns the dedicated noncached region. */
#define ETH_DMA __attribute__((section("SRAM3"), aligned(32)))
static ETH_DMADescTypeDef s_rx_desc[ETH_RX_DESC_CNT] ETH_DMA;
static ETH_DMADescTypeDef s_tx_desc[ETH_TX_DESC_CNT] ETH_DMA;
static uint8_t s_rx[ETH_RX_POOL][ETH_FRAME_SIZE] ETH_DMA;
static uint8_t s_tx[ETH_FRAME_SIZE] ETH_DMA;
typedef struct rx_node { struct rx_node *next; uint16_t length; bool used; } rx_node_t;
static rx_node_t s_nodes[ETH_RX_POOL];
static ETH_HandleTypeDef s_hal;
static struct netif s_netif;
static support_eth_status_t s_status;
static atomic_t s_registered;
static atomic_t s_link_dirty;
static atomic_t s_rx_log = 1;
static uint32_t s_last_rx_error;
static bool s_registration_started, s_mac_started;
K_MUTEX_DEFINE(s_admin);
K_MUTEX_DEFINE(s_hw_lock);
K_SEM_DEFINE(s_added, 0, 1);
K_SEM_DEFINE(s_service_start, 0, 1);
static const struct gpio_dt_spec s_reset = GPIO_DT_SPEC_GET(DT_NODELABEL(fct_eth_control), reset_gpios);

/* No interrupt handler calls lwIP. Initial port uses bounded polling in a thread. */
void HAL_ETH_MspInit(ETH_HandleTypeDef *handle)
{
    if (handle->Instance != ETH) { return; }
    __HAL_RCC_GPIOA_CLK_ENABLE(); __HAL_RCC_GPIOB_CLK_ENABLE();
    __HAL_RCC_GPIOC_CLK_ENABLE(); __HAL_RCC_GPIOG_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    __HAL_RCC_D2SRAM3_CLK_ENABLE();
    __HAL_RCC_ETH1MAC_CLK_ENABLE(); __HAL_RCC_ETH1TX_CLK_ENABLE(); __HAL_RCC_ETH1RX_CLK_ENABLE();
    GPIO_InitTypeDef pins = { .Mode = GPIO_MODE_AF_PP, .Pull = GPIO_NOPULL,
        .Speed = GPIO_SPEED_FREQ_VERY_HIGH, .Alternate = GPIO_AF11_ETH };
    pins.Pin = GPIO_PIN_1 | GPIO_PIN_2 | GPIO_PIN_7; HAL_GPIO_Init(GPIOA, &pins);
    pins.Pin = GPIO_PIN_11; HAL_GPIO_Init(GPIOB, &pins);
    pins.Pin = GPIO_PIN_1 | GPIO_PIN_4 | GPIO_PIN_5; HAL_GPIO_Init(GPIOC, &pins);
    pins.Pin = GPIO_PIN_13 | GPIO_PIN_14; HAL_GPIO_Init(GPIOG, &pins);
}

/* HAL calls these only while s_hw_lock is held. Hold nodes until pbuf COPY ends. */
void HAL_ETH_RxAllocateCallback(uint8_t **buffer)
{
    *buffer = NULL;
    for (size_t i = 0; i < ETH_RX_POOL; i++)
    {
        if (!s_nodes[i].used)
        {
            s_nodes[i] = (rx_node_t){ .used = true };
            *buffer = s_rx[i];
            return;
        }
    }
}
void HAL_ETH_RxLinkCallback(void **start, void **end, uint8_t *buffer, uint16_t length)
{
    uintptr_t offset = (uintptr_t) buffer - (uintptr_t) s_rx;
    if (offset >= sizeof(s_rx) || offset % ETH_FRAME_SIZE != 0U || length > ETH_FRAME_SIZE)
    {
        s_status.fault = -EIO;
        return;
    }
    rx_node_t *node = &s_nodes[offset / ETH_FRAME_SIZE];
    node->length = length; node->next = NULL;
    if (*start == NULL) { *start = node; }
    else { ((rx_node_t *) *end)->next = node; }
    *end = node;
}

/* Stop DMA before source buffers can ever be reused following a TX timeout. */
static void ethernet_fault(int error)
{
    s_status.hal_error = HAL_ETH_GetError(&s_hal);
    s_status.dma_error = HAL_ETH_GetDMAError(&s_hal);
    __HAL_RCC_ETH1MAC_FORCE_RESET();
    __HAL_RCC_ETH1MAC_RELEASE_RESET();
    __DSB();
    s_mac_started = false;
    s_status.link_up = false;
    s_status.fault = error;
    atomic_set(&s_link_dirty, 1);
}

static err_t ethernet_output(struct netif *netif, struct pbuf *packet)
{
    (void) netif;
    if (packet == NULL || packet->tot_len == 0U || packet->tot_len > ETH_FRAME_SIZE) { return ERR_BUF; }
    k_mutex_lock(&s_hw_lock, K_FOREVER);
    if (!s_status.link_up || s_status.fault != 0)
    { k_mutex_unlock(&s_hw_lock); return ERR_IF; }
    if (pbuf_copy_partial(packet, s_tx, packet->tot_len, 0) != packet->tot_len)
    { k_mutex_unlock(&s_hw_lock); return ERR_BUF; }
    ETH_BufferTypeDef buffer = { .buffer = s_tx, .len = packet->tot_len, .next = NULL };
    ETH_TxPacketConfigTypeDef config = { .Attributes = ETH_TX_PACKETS_FEATURES_CSUM |
        ETH_TX_PACKETS_FEATURES_CRCPAD, .ChecksumCtrl = ETH_CHECKSUM_DISABLE,
        .CRCPadCtrl = ETH_CRC_PAD_INSERT, .Length = packet->tot_len, .TxBuffer = &buffer, .pData = s_tx };
    __DSB();
    HAL_StatusTypeDef result = HAL_ETH_Transmit(&s_hal, &config, 50);
    if (result == HAL_OK) { result = HAL_ETH_ReleaseTxPacket(&s_hal); }
    if (result == HAL_OK) { s_status.tx_packets++; }
    else { s_status.tx_errors++; ethernet_fault(-EIO); }
    k_mutex_unlock(&s_hw_lock);
    return result == HAL_OK ? ERR_OK : ERR_IF;
}

static err_t ethernet_netif_init(struct netif *netif)
{
    netif->name[0] = 'a'; netif->name[1] = 'e';
    netif->hwaddr_len = 6; memcpy(netif->hwaddr, s_status.mac, 6);
    netif->mtu = 1500;
    netif->flags = NETIF_FLAG_BROADCAST | NETIF_FLAG_ETHARP | NETIF_FLAG_ETHERNET;
    netif->output = etharp_output;
    netif->linkoutput = ethernet_output;
    return ERR_OK;
}
static void add_interface(void *arg)
{
    (void) arg;
    ip4_addr_t ip, mask, gateway;
    IP4_ADDR(&ip, 192, 168, 88, 210); IP4_ADDR(&mask, 255, 255, 255, 0); IP4_ADDR(&gateway, 0, 0, 0, 0);
    if (netif_add(&s_netif, &ip, &mask, &gateway, NULL, ethernet_netif_init, tcpip_input) != NULL)
    {
        netif_set_default(&s_netif);
        netif_set_up(&s_netif);
        k_mutex_lock(&s_hw_lock, K_FOREVER);
        s_status.initialized = true;
        k_mutex_unlock(&s_hw_lock);
        atomic_set(&s_registered, 1);
        k_sem_give(&s_service_start);
    }
    k_sem_give(&s_added);
}
static void update_link(void *arg)
{
    (void) arg;
    k_mutex_lock(&s_hw_lock, K_FOREVER);
    bool up = s_status.link_up && s_status.fault == 0;
    k_mutex_unlock(&s_hw_lock);
    if (up) { netif_set_link_up(&s_netif); }
    else { netif_set_link_down(&s_netif); }
}

static int phy_read(uint32_t reg, uint32_t *value)
{
    return HAL_ETH_ReadPHYRegister(&s_hal, 0, reg, value) == HAL_OK ? 0 : -EIO;
}
static void poll_link(void)
{
    uint32_t bsr = 0, resolved = 0;
    if (phy_read(1, &bsr) != 0 || phy_read(1, &bsr) != 0 || phy_read(31, &resolved) != 0)
    { ethernet_fault(-EIO); return; }
    bool up = (bsr & 4U) != 0U && (resolved & 0x1000U) != 0U;
    uint16_t speed = 0;
    bool full = false;
    if (up)
    {
        switch (resolved & 0x1cU)
        {
            case 0x04: speed = 10; break;
            case 0x14: speed = 10; full = true; break;
            case 0x08: speed = 100; break;
            case 0x18: speed = 100; full = true; break;
            default: up = false; break;
        }
    }
    if (up != s_status.link_up || speed != s_status.speed_mbps || full != s_status.full_duplex)
    {
        if (s_mac_started) { (void) HAL_ETH_Stop(&s_hal); s_mac_started = false; }
        s_status.link_up = false;
        if (up)
        {
            ETH_MACConfigTypeDef config;
            HAL_ETH_GetMACConfig(&s_hal, &config);
            config.Speed = speed == 100 ? ETH_SPEED_100M : ETH_SPEED_10M;
            config.DuplexMode = full ? ETH_FULLDUPLEX_MODE : ETH_HALFDUPLEX_MODE;
            config.ChecksumOffload = DISABLE;
            config.DropTCPIPChecksumErrorPacket = DISABLE;
            config.ForwardRxErrorPacket = ENABLE;
            config.ForwardRxUndersizedGoodPacket = ENABLE;
            if (HAL_ETH_SetMACConfig(&s_hal, &config) != HAL_OK || HAL_ETH_Start(&s_hal) != HAL_OK)
            { ethernet_fault(-EIO); return; }
            s_mac_started = true;
            s_status.link_up = true;
        }
        s_status.speed_mbps = speed; s_status.full_duplex = full;
    }
}

static struct pbuf *receive_packet(void)
{
    void *data = NULL;
    if (!s_mac_started) { return NULL; }
    HAL_StatusTypeDef received = HAL_ETH_ReadData(&s_hal, &data);
    if (s_status.fault != 0) { ethernet_fault(s_status.fault); return NULL; }
    if (received != HAL_OK) { return NULL; }
    s_last_rx_error = 0;
    if (HAL_ETH_GetRxDataErrorCode(&s_hal, &s_last_rx_error) != HAL_OK)
    { ethernet_fault(-EIO); return NULL; }
    s_status.last_rx_error = s_last_rx_error;
    rx_node_t *node = data;
    size_t length = 0;
    uint32_t visited = 0;
    for (rx_node_t *part = node; part != NULL; part = part->next)
    {
        uintptr_t position = (uintptr_t) part - (uintptr_t) s_nodes;
        if (position >= sizeof(s_nodes) || position % sizeof(rx_node_t) != 0U)
        { ethernet_fault(-EIO); return NULL; }
        unsigned int index = (unsigned int) (position / sizeof(rx_node_t));
        if (!part->used || (visited & (1U << index)) != 0U || part->length > ETH_FRAME_SIZE)
        { ethernet_fault(-EIO); return NULL; }
        visited |= 1U << index;
        length += part->length;
    }
    s_status.rx_frames++;
    if (s_last_rx_error != 0U) { s_status.rx_error_packets++; }
    struct pbuf *packet = length > 0U && length <= ETH_FRAME_SIZE ? pbuf_alloc(PBUF_RAW, length, PBUF_POOL) : NULL;
    uint16_t offset = 0;
    for (rx_node_t *part = node; part != NULL; )
    {
        rx_node_t *next = part->next;
        size_t index = (size_t) (part - s_nodes);
        if (packet != NULL && pbuf_take_at(packet, s_rx[index], part->length, offset) != ERR_OK)
        { pbuf_free(packet); packet = NULL; }
        offset += part->length;
        part->used = false; part = next;
    }
    if (packet == NULL) { s_status.dropped++; }
    else if (s_last_rx_error == 0U) { s_status.rx_packets++; }
    return packet;
}
/* The CPU owns packet during this dump. Never print while holding s_hw_lock. */
static void trace_rx_packet(const struct pbuf *packet, uint32_t errors)
{
    if (atomic_get(&s_rx_log) == 0) { return; }
    const struct shell *shell = shell_backend_uart_get_ptr();
    if (shell == NULL) { return; }
    shell_print(shell, "ETH RX len=%u errors=0x%08x action=%s", packet->tot_len,
        errors, errors == 0U ? "lwIP input" : "dump then drop");
    uint8_t header[14];
    if (pbuf_copy_partial(packet, header, sizeof(header), 0) == sizeof(header))
    {
        shell_print(shell, "ETH RX dst=%02x:%02x:%02x:%02x:%02x:%02x src=%02x:%02x:%02x:%02x:%02x:%02x type=0x%02x%02x",
            header[0], header[1], header[2], header[3], header[4], header[5],
            header[6], header[7], header[8], header[9], header[10], header[11], header[12], header[13]);
    }
    for (uint16_t offset = 0; offset < packet->tot_len; offset += 16U)
    {
        uint8_t bytes[16];
        uint16_t count = pbuf_copy_partial(packet, bytes, sizeof(bytes), offset);
        char line[96];
        int used = snprintf(line, sizeof(line), "ETH RX %04x:", offset);
        for (uint16_t i = 0; i < count; i++)
        { used += snprintf(line + used, sizeof(line) - (size_t)used, " %02x", bytes[i]); }
        shell_print(shell, "%s", line);
    }
}
static void trace_rx_hardware(void)
{
    static uint32_t last_crc, last_align, last_missed;
    if (atomic_get(&s_rx_log) == 0) { return; }
    support_eth_status_t status;
    (void)support_eth_status(&status);
    if (!status.initialized || status.fault != 0) { return; }
    if (status.rx_crc_errors == last_crc && status.rx_alignment_errors == last_align && status.rx_missed == last_missed)
    { return; }
    last_crc = status.rx_crc_errors; last_align = status.rx_alignment_errors; last_missed = status.rx_missed;
    const struct shell *shell = shell_backend_uart_get_ptr();
    if (shell != NULL)
    {
        shell_print(shell, "ETH RX HW CRC=%u alignment=%u missed=0x%x DMACSR=0x%x (counters only, not raw bytes)",
            last_crc, last_align, last_missed, status.dma_status);
    }
}
void support_eth_set_rx_log(bool enabled) { atomic_set(&s_rx_log, enabled ? 1 : 0); }

static void ethernet_service(void *a, void *b, void *c)
{
    (void) a; (void) b; (void) c;
    k_sem_take(&s_service_start, K_FOREVER);
    int64_t next_link = 0, next_diagnostic = 0;
    for (;;)
    {
        for (unsigned int i = 0; i < ETH_RX_DESC_CNT; i++)
        {
            k_mutex_lock(&s_hw_lock, K_FOREVER);
            if (s_status.fault == 0 && k_uptime_get() >= next_link)
            { poll_link(); next_link = k_uptime_get() + 200; atomic_set(&s_link_dirty, 1); }
            uint32_t frames_before = s_status.rx_frames;
            struct pbuf *packet = s_status.fault == 0 ? receive_packet() : NULL;
            uint32_t errors = s_last_rx_error;
            bool frame_dropped = packet == NULL && s_status.rx_frames != frames_before;
            k_mutex_unlock(&s_hw_lock);
            if (packet == NULL)
            {
                if (frame_dropped && atomic_get(&s_rx_log) != 0)
                {
                    const struct shell *shell = shell_backend_uart_get_ptr();
                    if (shell != NULL) { shell_print(shell, "ETH RX dropped before dump: invalid length or pbuf memory/copy failure"); }
                }
                break;
            }
            trace_rx_packet(packet, errors);
            if (errors != 0U)
            {
                pbuf_free(packet);
                k_mutex_lock(&s_hw_lock, K_FOREVER); s_status.dropped++; k_mutex_unlock(&s_hw_lock);
                continue;
            }
            /* A successful input transfers pbuf ownership to lwIP. On failure
             * the polling thread still owns the packet and must free it.
             */
            if (s_netif.input(packet, &s_netif) != ERR_OK)
            {
                pbuf_free(packet);
                k_mutex_lock(&s_hw_lock, K_FOREVER); s_status.dropped++; k_mutex_unlock(&s_hw_lock);
            }
        }
        /* All netif state changes execute in the lwIP core, never in ISR/worker. */
        if (atomic_cas(&s_link_dirty, 1, 0) && tcpip_try_callback(update_link, NULL) != ERR_OK)
        { atomic_set(&s_link_dirty, 1); }
        if (k_uptime_get() >= next_diagnostic)
        { trace_rx_hardware(); next_diagnostic = k_uptime_get() + 1000; }
        k_sleep(K_MSEC(2));
    }
}
K_THREAD_DEFINE(s_eth_thread, 3072, ethernet_service, NULL, NULL, NULL, 15, 0, 0);

int support_eth_start(void)
{
    if (!support_network_is_ready()) { return -EAGAIN; }
    k_mutex_lock(&s_admin, K_FOREVER);
    if (atomic_get(&s_registered) != 0)
    {
        k_mutex_lock(&s_hw_lock, K_FOREVER); int error = s_status.fault; k_mutex_unlock(&s_hw_lock);
        k_mutex_unlock(&s_admin); return error;
    }
    if (s_registration_started) { k_mutex_unlock(&s_admin); return -EINPROGRESS; }
    int result = gpio_is_ready_dt(&s_reset) ? gpio_pin_configure_dt(&s_reset, GPIO_OUTPUT_ACTIVE) : -ENODEV;
    if (result == 0)
    {
        k_sleep(K_MSEC(100)); result = gpio_pin_set_dt(&s_reset, 0); k_sleep(K_MSEC(100));
    }
    k_mutex_lock(&s_hw_lock, K_FOREVER);
    memset(&s_status, 0, sizeof(s_status));
    if (result == 0)
    {
        memset(&s_hal, 0, sizeof(s_hal)); memset(s_nodes, 0, sizeof(s_nodes));
        uint32_t uid = HAL_GetUIDw0() ^ HAL_GetUIDw2();
        s_status.mac[0] = 0x02; s_status.mac[1] = (uint8_t) HAL_GetUIDw1();
        for (unsigned int i = 0; i < 4; i++) { s_status.mac[i + 2] = (uint8_t) (uid >> (i * 8)); }
        s_hal.Instance = ETH;
        s_hal.Init = (ETH_InitTypeDef){ .MACAddr = s_status.mac, .MediaInterface = HAL_ETH_RMII_MODE,
            .RxDesc = s_rx_desc, .TxDesc = s_tx_desc, .RxBuffLen = ETH_FRAME_SIZE };
        __HAL_RCC_ETH1MAC_CLK_ENABLE(); __HAL_RCC_ETH1MAC_FORCE_RESET(); __HAL_RCC_ETH1MAC_RELEASE_RESET();
        result = HAL_ETH_Init(&s_hal) == HAL_OK ? 0 : -EIO;
        if (result == 0)
        {
            ETH_MACFilterConfigTypeDef filter = {0};
            filter.PromiscuousMode = ENABLE;
            filter.ReceiveAllMode = ENABLE;
            filter.PassAllMulticast = ENABLE;
            filter.BroadcastFilter = DISABLE;
            result = HAL_ETH_SetMACFilterConfig(&s_hal, &filter) == HAL_OK ? 0 : -EIO;
        }
    }
    if (result == 0)
    {
        HAL_ETH_SetMDIOClockRange(&s_hal);
        uint32_t id1 = 0, id2 = 0;
        result = phy_read(2, &id1);
        if (result == 0) { result = phy_read(3, &id2); }
        s_status.phy_id1 = (uint16_t) id1; s_status.phy_id2 = (uint16_t) id2;
        if (result == 0 && (id1 != 0x0007U || (id2 & 0xfff0U) != 0xc0f0U)) { result = -ENODEV; }
        if (result == 0 && HAL_ETH_WritePHYRegister(&s_hal, 0, 0, 0x8000) != HAL_OK) { result = -EIO; }
        int64_t until = k_uptime_get() + 1000;
        uint32_t control = 0x8000;
        while (result == 0 && (control & 0x8000U) != 0U)
        {
            result = phy_read(0, &control);
            if (k_uptime_get() >= until) { result = -ETIMEDOUT; }
            if ((control & 0x8000U) != 0U) { k_sleep(K_MSEC(10)); }
        }
        if (result == 0 && HAL_ETH_WritePHYRegister(&s_hal, 0, 0, 0x1200) != HAL_OK) { result = -EIO; }
    }
    if (result != 0)
    {
        ethernet_fault(result);
        k_mutex_unlock(&s_hw_lock); k_mutex_unlock(&s_admin); return result;
    }
    k_mutex_unlock(&s_hw_lock);
    /* A registration timeout can leave add_interface queued in the lwIP core.
     * Keep the guard set to prevent a second registration request.
     */
    s_registration_started = true;
    k_sem_reset(&s_added);
    err_t error = tcpip_callback(add_interface, NULL);
    if (error != ERR_OK) { s_registration_started = false; result = -ENOMEM; }
    else if (k_sem_take(&s_added, K_MSEC(2000)) != 0) { result = -ETIMEDOUT; }
    else if (atomic_get(&s_registered) == 0) { result = -EIO; }
    k_mutex_unlock(&s_admin);
    return result;
}
int support_eth_status(support_eth_status_t *status)
{
    if (status == NULL) { return -EINVAL; }
    k_mutex_lock(&s_hw_lock, K_FOREVER);
    *status = s_status;
    status->rx_log_enabled = atomic_get(&s_rx_log) != 0;
    if (s_status.initialized && s_status.fault == 0)
    {
        /* Read live status: polling HAL does not necessarily update ErrorCode. */
        status->rx_good = ETH->MMCRUPGR;
        status->rx_crc_errors = ETH->MMCRCRCEPR;
        status->rx_alignment_errors = ETH->MMCRAEPR;
        status->rx_missed = ETH->MTLRQMPOCR;
        status->mac_filter = ETH->MACPFR;
        status->mac_control = ETH->MACCR;
        status->dma_status = ETH->DMACSR;
        status->dma_rx_control = ETH->DMACRCR;
        for (unsigned int i = 0; i < 4; i++) { status->rx_desc[i] = s_rx_desc[i].DESC3; }
    }
    k_mutex_unlock(&s_hw_lock);
    return 0;
}


static int ethernet_loopback(bool phy_loopback)
{
    uint8_t expected[100], received[100];
    static uint32_t sequence;
    int result = -ETIMEDOUT;
    k_mutex_lock(&s_hw_lock, K_FOREVER);
    if (!s_status.initialized || !s_status.link_up || s_status.fault != 0)
    {
        int error = s_status.fault != 0 ? s_status.fault : -ENOLINK;
        k_mutex_unlock(&s_hw_lock);
        return error;
    }
    uint32_t saved_phy = 0;
    bool phy_changed = false, io_failed = false;
    ETH_MACConfigTypeDef saved, loop;
    HAL_ETH_GetMACConfig(&s_hal, &saved);
    loop = saved;
    loop.LoopbackMode = phy_loopback ? DISABLE : ENABLE;
    loop.DuplexMode = ETH_FULLDUPLEX_MODE;
    loop.Speed = ETH_SPEED_100M;
    if (HAL_ETH_Stop(&s_hal) != HAL_OK)
    { ethernet_fault(-EIO); k_mutex_unlock(&s_hw_lock); return -EIO; }
    s_mac_started = false;
    if (phy_loopback)
    {
        if (phy_read(0, &saved_phy) != 0) { io_failed = true; goto restore; }
        phy_changed = true; /* Restore even if the write reports an error. */
        /* BMCR: near-end loopback, forced 100M/full; autoneg disabled. */
        if (HAL_ETH_WritePHYRegister(&s_hal, 0, 0, 0x6100) != HAL_OK)
        { io_failed = true; goto restore; }
        k_sleep(K_MSEC(50));
        uint32_t verify = 0;
        if (phy_read(0, &verify) != 0 || (verify & 0x7d00U) != 0x6100U)
        { io_failed = true; goto restore; }
    }
    if (HAL_ETH_SetMACConfig(&s_hal, &loop) != HAL_OK || HAL_ETH_Start(&s_hal) != HAL_OK)
    { io_failed = true; goto restore; }
    s_mac_started = true;
    memcpy(expected, s_status.mac, 6);
    memcpy(expected + 6, s_status.mac, 6);
    expected[12] = 0x88; expected[13] = 0xb5; /* Local experimental EtherType. */
    sequence++;
    memcpy(expected + 14, &sequence, sizeof(sequence));
    for (unsigned int i = 18; i < sizeof(expected); i++) { expected[i] = (uint8_t)(i ^ 0xa7U); }
    memcpy(s_tx, expected, sizeof(expected));
    ETH_BufferTypeDef buffer = { .buffer = s_tx, .len = sizeof(expected), .next = NULL };
    ETH_TxPacketConfigTypeDef config = { .Attributes = ETH_TX_PACKETS_FEATURES_CSUM |
        ETH_TX_PACKETS_FEATURES_CRCPAD, .ChecksumCtrl = ETH_CHECKSUM_DISABLE,
        .CRCPadCtrl = ETH_CRC_PAD_INSERT, .Length = sizeof(expected), .TxBuffer = &buffer, .pData = s_tx };
    __DSB();
    if (HAL_ETH_Transmit(&s_hal, &config, 50) != HAL_OK || HAL_ETH_ReleaseTxPacket(&s_hal) != HAL_OK)
    { io_failed = true; goto restore; }
    int64_t until = k_uptime_get() + 200;
    while (k_uptime_get() < until && s_status.fault == 0)
    {
        struct pbuf *packet = receive_packet();
        if (packet != NULL)
        {
            bool match = s_last_rx_error == 0U && packet->tot_len == sizeof(expected) &&
                pbuf_copy_partial(packet, received, sizeof(received), 0) == sizeof(received) &&
                memcmp(received, expected, sizeof(expected)) == 0;
            pbuf_free(packet);
            if (match) { result = 0; break; }
        }
        k_sleep(K_MSEC(1));
    }
restore:
    if (phy_changed)
    {
        /* Restart autoneg if it was enabled before the diagnostic. */
        uint32_t control = saved_phy | ((saved_phy & 0x1000U) != 0U ? 0x0200U : 0U);
        HAL_ETH_SetMDIOClockRange(&s_hal);
        if (HAL_ETH_WritePHYRegister(&s_hal, 0, 0, control) != HAL_OK) { io_failed = true; }
    }
    if (io_failed) { ethernet_fault(-EIO); }
    /* Never let loopback leak into normal traffic, including on timeout. */
    if (s_status.fault != 0) { result = s_status.fault; }
    else if (HAL_ETH_Stop(&s_hal) != HAL_OK || HAL_ETH_SetMACConfig(&s_hal, &saved) != HAL_OK ||
        HAL_ETH_Start(&s_hal) != HAL_OK)
    { ethernet_fault(-EIO); result = -EIO; }
    if (phy_loopback)
    {
        s_status.link_up = false;
        s_status.speed_mbps = 0;
        atomic_set(&s_link_dirty, 1);
    }
    k_mutex_unlock(&s_hw_lock);
    return result;
}
int support_eth_mac_loopback(void) { return ethernet_loopback(false); }
int support_eth_phy_loopback(void) { return ethernet_loopback(true); }
