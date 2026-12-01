#ifndef TEST_SHELL_UART_SHIM_H
#define TEST_SHELL_UART_SHIM_H
#include "shell.h"
const struct shell *shell_backend_uart_get_ptr(void);
#endif
