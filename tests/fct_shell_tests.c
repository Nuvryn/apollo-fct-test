/** @file fct_shell_tests.c @brief Exercise actual Shell help/dispatch with captured output. */
#include <assert.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "../app/fct/shell.c"

static struct shell s_shell;
static char s_output[8192];
static size_t s_length;
static unsigned int s_submissions, s_loop_calls;
static bool s_busy;
static int s_loop_result;
static const fct_case_info_t s_info[] = {
    {"ethernet", "UDP echo", true, 90000, "fct run ethernet",
        "Connect cable; PC=192.168.88.200/24", "Verify UDP then confirm", "Matching echo"},
    {"can-tx", "External CAN TX", true, 7000, "fct can tx <bitrate> <std|ext> <id> <hex|->",
        "P10=CAN; active peer ACK required", "Peer captures payload", "TX complete"},
    {"ethernet-tx", "Continuous broadcast", true, 0, "fct run ethernet-tx",
        "Cable and PC capture ready", "fct stop", "UDP seq increases"}
};
static void test_print(const char *format, va_list args)
{
    int count = vsnprintf(s_output + s_length, sizeof(s_output) - s_length, format, args);
    assert(count >= 0 && (size_t)count + 1U < sizeof(s_output) - s_length);
    s_length += (size_t)count;
    s_output[s_length++] = '\n'; s_output[s_length] = '\0';
}
void shell_print(const struct shell *shell, const char *format, ...)
{
    (void)shell;
    va_list args; va_start(args, format); test_print(format, args); va_end(args);
}
void shell_error(const struct shell *shell, const char *format, ...)
{
    (void)shell;
    va_list args; va_start(args, format); test_print(format, args); va_end(args);
}
const struct shell *shell_backend_uart_get_ptr(void) { return &s_shell; }
size_t fct_count(void) { return sizeof(s_info) / sizeof(s_info[0]); }
const fct_case_info_t *fct_info(size_t index) { return index < fct_count() ? &s_info[index] : NULL; }
int fct_start(const char *id)
{
    s_submissions++;
    if (s_busy) { return -EBUSY; }
    if (strcmp(id, "can-tx") == 0) { return -EINVAL; }
    return strcmp(id, "ethernet") == 0 || strcmp(id, "all") == 0 ? 0 : -ENOENT;
}
bool fct_busy(void) { return s_busy; }
int fct_stop(void) { return 0; }
int fct_confirm(bool passed) { (void)passed; return 0; }
int fct_i2c_probe(uint16_t address) { (void)address; return 0; }
int fct_result(size_t index, fct_result_t *out) { (void)index; (void)out; return -ENOSYS; }
const char *fct_state_name(fct_state_t state) { (void)state; return "NOT_RUN"; }
int fct_can_parse(bool tx, const char *rate, const char *format, const char *id, const char *data, fct_can_request_t *out)
{ (void)tx; (void)rate; (void)format; (void)id; (void)data; (void)out; return -ENOSYS; }
int fct_start_can(const fct_can_request_t *request) { (void)request; return -ENOSYS; }
int fct_eeprom_parse_read(const char *offset, const char *length, fct_eeprom_read_t *out)
{ (void)offset; (void)length; (void)out; return -ENOSYS; }
int fct_start_eeprom_read(const fct_eeprom_read_t *request) { (void)request; return -ENOSYS; }
int support_lcd_log_enable(bool enabled) { (void)enabled; return 0; }
int support_lcd_log_clear(void) { return 0; }
void support_lcd_log_write(const char *text) { (void)text; }
int support_eth_status(support_eth_status_t *out) { memset(out, 0, sizeof(*out)); return 0; }
void support_eth_set_rx_log(bool enabled) { (void)enabled; }
int support_eth_mac_loopback(void) { s_loop_calls++; return s_loop_result; }
int support_eth_phy_loopback(void) { s_loop_calls++; return s_loop_result; }

static void test_reset_output(void) { s_length = 0; s_output[0] = '\0'; }
static const struct shell_static_entry *test_find(const struct shell_static_entry *entries, const char *name)
{
    for (; entries->syntax != NULL; entries++)
    { if (strcmp(entries->syntax, name) == 0) { return entries; } }
    assert(!"Missing registered command"); return NULL;
}
int main(void)
{
    assert(strstr(s_registered_root.help, "fct list") && strstr(s_registered_root.help, "fct info <id>"));
    const struct shell_static_entry *run = test_find(s_fct_commands, "run");
    assert(run->mandatory == 1U && run->optional == 1U);
    char *args[] = {"run", "ethernet"};
    assert(run->handler(&s_shell, 1, args) == 0 && s_submissions == 0U);
    assert(strstr(s_output, "ethernet [interactive]") && strstr(s_output, "Command: fct can tx"));
    assert(strstr(s_output, "fct info <id>"));
    test_reset_output();
    assert(run->handler(&s_shell, 2, args) == 0 && s_submissions == 1U);
    assert(strstr(s_output, "Accepted"));
    args[1] = "can-tx"; test_reset_output();
    assert(run->handler(&s_shell, 2, args) == -EINVAL && strstr(s_output, "fct info can-tx"));
    args[1] = "missing"; test_reset_output();
    assert(run->handler(&s_shell, 2, args) == -ENOENT && strstr(s_output, "fct list"));
    const struct shell_static_entry *info = test_find(s_fct_commands, "info");
    args[0] = "info"; args[1] = "ethernet"; test_reset_output();
    unsigned int before = s_submissions;
    s_busy = true; /* Inspecting instructions is allowed while a test is active. */
    assert(info->handler(&s_shell, 2, args) == 0 && s_submissions == before);
    assert(strstr(s_output, "Prepare: Connect cable") && strstr(s_output, "Action: Verify UDP") && strstr(s_output, "Expect: Matching echo"));
    assert(strstr(s_output, "Timeout: 90000 ms"));
    args[1] = "ethernet-tx"; test_reset_output();
    assert(info->handler(&s_shell, 2, args) == 0 && strstr(s_output, "Timeout: none; use fct stop"));
    args[1] = "missing"; test_reset_output();
    assert(info->handler(&s_shell, 2, args) == -ENOENT && strstr(s_output, "fct list"));
    const char *loops[] = {"loopback", "phy-loopback"};
    for (size_t idx = 0; idx < 2U; idx++)
    {
        const struct shell_static_entry *loop = test_find(s_net_commands, loops[idx]);
        test_reset_output();
        assert(loop->handler(&s_shell, 1, args) == -EBUSY && s_loop_calls == idx * 3U);
        s_busy = false; s_loop_result = -ENOLINK;
        assert(loop->handler(&s_shell, 1, args) == -ENOLINK);
        assert(strstr(s_output, "Not started:") && strstr(s_output, "fct net status"));
        assert(strstr(s_output, "FAIL") == NULL);
        test_reset_output(); s_loop_result = -ETIMEDOUT;
        assert(loop->handler(&s_shell, 1, args) == -ETIMEDOUT && strstr(s_output, "FAIL"));
        test_reset_output(); s_loop_result = 0;
        assert(loop->handler(&s_shell, 1, args) == 0 && strstr(s_output, "PASS"));
        assert(strstr(s_output, "Prepare:") && strstr(s_output, "Expect:"));
        s_busy = true;
    }
    puts("PASS: test discovery, command syntax, prerequisite/expectation help and loopback admission messages");
    return 0;
}
