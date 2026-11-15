/** @file ethernet.h @brief Optional physical LAN8720/lwIP interface, started explicitly. */
#ifndef SUPPORT_ETHERNET_H
#define SUPPORT_ETHERNET_H
#include <stdbool.h>
#include <stdint.h>
#define SUPPORT_ETH_UDP_PORT 5001U
#define SUPPORT_ETH_TX_PORT 5002U
#define SUPPORT_ETH_IP "192.168.88.210"
typedef struct {
    bool initialized, link_up, full_duplex;
    uint16_t phy_id1, phy_id2, speed_mbps;
    uint8_t mac[6];
    uint32_t rx_packets, tx_packets, dropped, tx_errors, hal_error, dma_error;
    uint32_t mac_control, dma_status, dma_rx_control, rx_desc[4];
    uint32_t rx_good, rx_crc_errors, rx_alignment_errors, rx_missed, mac_filter;
    uint32_t rx_frames, rx_error_packets, last_rx_error;
    bool rx_log_enabled;
    int fault;
} support_eth_status_t;
int support_eth_start(void);
/* Diagnostic: requires initialized/up interface; pauses traffic briefly. */
int support_eth_mac_loopback(void);
int support_eth_phy_loopback(void);
int support_eth_status(support_eth_status_t *status);
void support_eth_set_rx_log(bool enabled);
#endif
