#include <errno.h>
#include "support/lcd_log.h"
int support_lcd_log_enable(bool enabled)
{
    (void) enabled;
    return -ENOSYS;
}
int support_lcd_log_clear(void)
{
    return -ENOSYS;
}
void support_lcd_log_write(const char *text)
{
    (void) text;
}
void support_lcd_log_suspend(bool suspended)
{
    (void) suspended;
}
