#ifndef TEST_SHELL_SHIM_H
#define TEST_SHELL_SHIM_H
#include <stddef.h>
struct shell { int unused; };
struct shell_static_entry
{
    const char *syntax;
    const void *subcmd;
    const char *help;
    int (*handler)(const struct shell *, size_t, char **);
    unsigned int mandatory, optional;
};
void shell_print(const struct shell *shell, const char *format, ...);
void shell_error(const struct shell *shell, const char *format, ...);
#define SHELL_CMD_ARG(token, children, text, callback, required, extra) \
    {#token, children, text, callback, required, extra}
#define SHELL_CMD(token, children, text, callback) SHELL_CMD_ARG(token, children, text, callback, 0, 0)
#define SHELL_SUBCMD_SET_END {NULL, NULL, NULL, NULL, 0, 0}
#define SHELL_STATIC_SUBCMD_SET_CREATE(name, ...) static const struct shell_static_entry name[] = {__VA_ARGS__}
#define SHELL_CMD_REGISTER(token, children, text, callback) \
    static const struct shell_static_entry s_registered_root = SHELL_CMD(token, children, text, callback)
#endif
