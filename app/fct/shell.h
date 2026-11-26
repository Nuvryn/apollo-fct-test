/** @file shell.h @brief Native shell output adapter. */
#ifndef FCT_SHELL_H
#define FCT_SHELL_H
/**
 * @brief Write a NUL-terminated FCT message to the UART Shell and optional LCD log.
 * @param[in] text Message consumed before return; the caller retains ownership.
 * @note No return value. Supports worker-thread output, not ISR calls.
 */
void fct_shell_output(const char *text);
#endif
