/** @file lcd_log.h @brief Optional FCT text mirror; task context only. */
#ifndef SUPPORT_LCD_LOG_H
#define SUPPORT_LCD_LOG_H
#include <stdbool.h>
/* Shell controls must be called only while FCT is idle. */
int support_lcd_log_enable(bool enabled);
int support_lcd_log_clear(void);
void support_lcd_log_write(const char *text);
/* FCT worker suspends rendering while a display test owns the framebuffer. */
void support_lcd_log_suspend(bool suspended);
#endif
