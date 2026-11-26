/**
 * @file shell.c
 * @brief Adapt Zephyr Shell commands to FCT requests and mirror worker output.
 * @details Test submission returns control to the shell immediately so the
 *          operator can query status, confirm observations or request a stop.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/shell/shell.h>
#include <zephyr/shell/shell_uart.h>
#include "fct/fct.h"
#include "fct/can_test.h"
#include "fct/eeprom_test.h"
#include "fct/shell.h"
#include "support/lcd_log.h"
#include "support/ethernet.h"

void fct_shell_output(const char *text)
{
    const struct shell *shell = shell_backend_uart_get_ptr();
    if (shell != NULL)
    {
        shell_print(shell, "%s", text);
    }
    support_lcd_log_write(text);
}

static int fct_shell_result(const struct shell *shell, int result)
{
    if (result != 0)
    {
        shell_error(shell, "error %d (%s)", result,
            result == -EBUSY ? "test session busy" : result == -ENOENT ? "unknown test"
                                                 : result == -EALREADY ? "already idle"
                                                                       : "command rejected or device unavailable");
    }
    return result;
}

static int cmd_list(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    (void) argv;
    for (size_t idx = 0; idx < fct_count(); idx++)
    {
        const fct_case_info_t *info = fct_info(idx);
        shell_print(shell, "%s [%s]: %s", info->id,
            info->interactive ? "interactive" : "automatic", info->description);
    }
    return 0;
}

static int cmd_info(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    for (size_t idx = 0; idx < fct_count(); idx++)
    {
        const fct_case_info_t *info = fct_info(idx);
        if (strcmp(argv[1], info->id) == 0)
        {
            shell_print(shell, "%s: %s; timeout=%u ms", info->id, info->description,
                (unsigned int) info->timeout_ms);
            return 0;
        }
    }
    return fct_shell_result(shell, -ENOENT);
}

static int cmd_run(const struct shell *shell, size_t argc, char **argv)
{
    int result;
    (void) argc;
    result = fct_start(argv[1]);
    if (result == 0)
    {
        shell_print(shell, "Accepted; use fct results / fct stop");
    }
    return fct_shell_result(shell, result);
}

static int cmd_status(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    (void) argv;
    shell_print(shell, "%s", fct_busy() ? "busy" : "idle");
    return 0;
}

static int cmd_results(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    (void) argv;
    for (size_t idx = 0; idx < fct_count(); idx++)
    {
        fct_result_t result;
        int status = fct_result(idx, &result);
        if (status != 0)
        {
            return fct_shell_result(shell, status);
        }
        shell_print(shell, "%s %s %u ms: %s", fct_info(idx)->id,
            fct_state_name(result.state), (unsigned int) result.elapsed_ms, result.reason);
    }
    return 0;
}

static int cmd_stop(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    (void) argv;
    return fct_shell_result(shell, fct_stop());
}

static int cmd_confirm(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    if (strcmp(argv[1], "pass") != 0 && strcmp(argv[1], "fail") != 0)
    {
        return fct_shell_result(shell, -EINVAL);
    }
    return fct_shell_result(shell, fct_confirm(strcmp(argv[1], "pass") == 0));
}

static int cmd_probe(const struct shell *shell, size_t argc, char **argv)
{
    char *end;
    unsigned long address;
    int result;
    (void) argc;
    errno = 0;
    address = strtoul(argv[1], &end, 0);
    if (errno != 0 || end == argv[1] || *end != '\0' || address < 0x08UL || address > 0x77UL)
    {
        return fct_shell_result(shell, -EINVAL);
    }
    result = fct_i2c_probe((uint16_t) address);
    shell_print(shell, "0x%02lx: %s (error %d); ACK does not prove device function", address,
        result == 0 ? "ACK" : "no ACK / transfer error", result);
    return result;
}

static int cmd_can_submit(const struct shell *shell, char **argv, bool transmit)
{
    fct_can_request_t request;
    int result = fct_can_parse(transmit, argv[1], argv[2], argv[3], argv[4], &request);
    if (result == 0)
    {
        result = fct_start_can(&request);
    }
    if (result == 0)
    {
        shell_print(shell, "Accepted; P10=CAN, shared OTG USB unused; use fct results / fct stop");
    }
    return fct_shell_result(shell, result);
}
static int cmd_can_tx(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    return cmd_can_submit(shell, argv, true);
}
static int cmd_can_rx(const struct shell *shell, size_t argc, char **argv)
{
    (void) argc;
    return cmd_can_submit(shell, argv, false);
}
static int cmd_eeprom_read(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc;
    fct_eeprom_read_t request;
    int result = fct_eeprom_parse_read(argv[1], argv[2], &request);
    if (result == 0) { result = fct_start_eeprom_read(&request); }
    if (result == 0) { shell_print(shell, "Accepted EEPROM read; use fct results / fct stop"); }
    return fct_shell_result(shell, result);
}
static int cmd_eeprom_test(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc; (void)argv;
    int result = fct_start("eeprom-test");
    if (result == 0) { shell_print(shell, "Accepted write/restore test 0xf8..0xff; keep power on; fct results"); }
    return fct_shell_result(shell, result);
}
SHELL_STATIC_SUBCMD_SET_CREATE(s_eeprom_commands,
    SHELL_CMD_ARG(read, NULL, "<offset:0..255> <length:1..256>; read only", cmd_eeprom_read, 3, 0),
    SHELL_CMD_ARG(test, NULL, "Write test last page with backup/restore; keep power on", cmd_eeprom_test, 1, 0),
    SHELL_SUBCMD_SET_END);
SHELL_STATIC_SUBCMD_SET_CREATE(s_can_commands,
    SHELL_CMD_ARG(tx, NULL, "<bitrate> <std|ext> <id> <hex|->; peer ACK required", cmd_can_tx, 5, 0),
    SHELL_CMD_ARG(rx, NULL, "<bitrate> <std|ext> <id> <wait_ms:10..5000>; normal mode with ACK", cmd_can_rx, 5, 0),
    SHELL_SUBCMD_SET_END);
SHELL_STATIC_SUBCMD_SET_CREATE(s_i2c_commands,
    SHELL_CMD_ARG(probe, NULL, "Address-only probe, e.g. 0x50; no data write", cmd_probe, 2, 0),
    SHELL_SUBCMD_SET_END);
static int cmd_lcd_log(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc;
    if (fct_busy()) { return fct_shell_result(shell, -EBUSY); }
    int result;
    if (strcmp(argv[1], "on") == 0 || strcmp(argv[1], "test") == 0)
    {
        result = support_lcd_log_enable(true);
        if (result == 0 && strcmp(argv[1], "test") == 0)
        {
            fct_shell_output("LCD log DEMO ONLY: readable ASCII text");
            fct_shell_output("DEMO PASS: sample color, not a hardware test result");
            fct_shell_output("DEMO FAIL: sample color, not a hardware test result");
        }
    }
    else if (strcmp(argv[1], "off") == 0) { result = support_lcd_log_enable(false); }
    else if (strcmp(argv[1], "clear") == 0) { result = support_lcd_log_clear(); }
    else { result = -EINVAL; }
    return fct_shell_result(shell, result);
}
static int cmd_net_status(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc; (void)argv;
    support_eth_status_t status;
    int result = support_eth_status(&status);
    if (result != 0) { return fct_shell_result(shell, result); }
    shell_print(shell, "ETH initialized=%u link=%u speed=%u duplex=%s fault=%d",
        status.initialized, status.link_up, status.speed_mbps, status.full_duplex ? "full" : "half", status.fault);
    shell_print(shell, "PHY=%04x:%04x MAC=%02x:%02x:%02x:%02x:%02x:%02x IP=" SUPPORT_ETH_IP "/24",
        status.phy_id1, status.phy_id2, status.mac[0], status.mac[1], status.mac[2], status.mac[3], status.mac[4], status.mac[5]);
    shell_print(shell, "RX=%u TX=%u dropped=%u TX-errors=%u HAL=0x%x DMA=0x%x",
        status.rx_packets, status.tx_packets, status.dropped, status.tx_errors, status.hal_error, status.dma_error);
    shell_print(shell, "RX frames=%u error-frames=%u last-error=0x%x raw-log=%s; diagnostic MAC filters enabled",
        status.rx_frames, status.rx_error_packets, status.last_rx_error, status.rx_log_enabled ? "on" : "off");
    shell_print(shell, "MACCR=0x%08x DMACSR=0x%08x DMACRCR=0x%08x",
        status.mac_control, status.dma_status, status.dma_rx_control);
    shell_print(shell, "MAC RX-unicast=%u CRC-errors=%u alignment-errors=%u MTL-missed=0x%x filter=0x%x",
        status.rx_good, status.rx_crc_errors, status.rx_alignment_errors, status.rx_missed, status.mac_filter);
    shell_print(shell, "RX DESC3=%08x %08x %08x %08x",
        status.rx_desc[0], status.rx_desc[1], status.rx_desc[2], status.rx_desc[3]);
    return 0;
}
static int cmd_net_loopback(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc; (void)argv;
    if (fct_busy()) { return fct_shell_result(shell, -EBUSY); }
    int result = support_eth_mac_loopback();
    shell_print(shell, "MAC internal loopback: %s (%d); excludes PHY/cable", result == 0 ? "PASS" : "FAIL", result);
    return fct_shell_result(shell, result);
}
static int cmd_net_phy_loopback(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc; (void)argv;
    if (fct_busy()) { return fct_shell_result(shell, -EBUSY); }
    int result = support_eth_phy_loopback();
    shell_print(shell, "PHY near-end loopback: %s (%d); includes RMII, excludes cable; wait for renegotiation",
        result == 0 ? "PASS" : "FAIL", result);
    return fct_shell_result(shell, result);
}
static int cmd_net_rx_log(const struct shell *shell, size_t argc, char **argv)
{
    (void)argc;
    if (strcmp(argv[1], "on") != 0 && strcmp(argv[1], "off") != 0) { return -EINVAL; }
    bool enabled = strcmp(argv[1], "on") == 0;
    support_eth_set_rx_log(enabled);
    shell_print(shell, "ETH RX raw logging %s; MAC diagnostic filters remain enabled", enabled ? "on" : "off");
    return 0;
}
SHELL_STATIC_SUBCMD_SET_CREATE(s_net_commands,
    SHELL_CMD_ARG(rx-log, NULL, "on|off; full raw RX dump (default on)", cmd_net_rx_log, 2, 0),
    SHELL_CMD_ARG(phy-loopback, NULL, "LAN8720 near-end loopback; requires idle FCT and initialized link", cmd_net_phy_loopback, 1, 0),
    SHELL_CMD_ARG(loopback, NULL, "MAC internal loopback; requires idle FCT and initialized link", cmd_net_loopback, 1, 0),
    SHELL_CMD_ARG(status, NULL, "Physical LAN8720 link, IP and packet counters", cmd_net_status, 1, 0),
    SHELL_SUBCMD_SET_END);
SHELL_STATIC_SUBCMD_SET_CREATE(s_fct_commands,
    SHELL_CMD(net, &s_net_commands, "Physical Ethernet diagnostics", NULL),
    SHELL_CMD_ARG(lcd-log, NULL, "on|off|clear|test; mirror FCT output on LCD", cmd_lcd_log, 2, 0),
    SHELL_CMD_ARG(list, NULL, "List implemented tests", cmd_list, 1, 0),
    SHELL_CMD_ARG(info, NULL, "Describe one test", cmd_info, 2, 0),
    SHELL_CMD_ARG(run, NULL, "Run <id|all>; all excludes interactive tests", cmd_run, 2, 0),
    SHELL_CMD_ARG(status, NULL, "Worker state", cmd_status, 1, 0),
    SHELL_CMD_ARG(results, NULL, "RAM-only results", cmd_results, 1, 0),
    SHELL_CMD_ARG(stop, NULL, "Request cancellation", cmd_stop, 1, 0),
    SHELL_CMD_ARG(confirm, NULL, "Confirm current observation: pass|fail", cmd_confirm, 2, 0),
    SHELL_CMD(can, &s_can_commands, "External classic-CAN tests; P10/USB conflict", NULL),
    SHELL_CMD(eeprom, &s_eeprom_commands, "AT24C02 at 0x50 on I2C2", NULL),
    SHELL_CMD(i2c, &s_i2c_commands, "Manual I2C diagnostics", NULL),
    SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(fct, &s_fct_commands, "Apollo V1 functional tests", NULL);
