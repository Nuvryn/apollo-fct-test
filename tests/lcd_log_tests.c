/** @file lcd_log_tests.c @brief Real renderer with a fake RGB565 framebuffer. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include "support/lcd_log.h"
#include "hal/hal_display.h"
static uint16_t s_frame[600][1024];
static uint16_t s_last_line[20][1024];
static unsigned int s_writes;
static int s_error;
static bool s_blank;
int k_mutex_lock(struct k_mutex *mutex, int64_t timeout)
{
    (void) timeout;
    assert(!mutex->locked);
    mutex->locked = 1;
    return 0;
}
int k_mutex_unlock(struct k_mutex *mutex)
{
    assert(mutex->locked);
    mutex->locked = 0;
    return 0;
}
int hal_display_ready(void)
{
    return s_error;
}
int hal_display_blanking(bool blank)
{
    s_blank = blank;
    return s_error;
}
int hal_display_write_row(uint16_t y, const uint16_t *pixels, uint16_t count)
{
    assert(y < 600 && count == 1024);
    if (s_error != 0)
    {
        return s_error;
    }
    memcpy(s_frame[y], pixels, count * sizeof(*pixels));
    s_writes++;
    return 0;
}
static unsigned int pixels(unsigned int y, uint16_t color)
{
    unsigned int count = 0;
    for (unsigned int row = y; row < y + 20; row++)
    {
        for (unsigned int x = 0; x < 1024; x++)
        {
            if (s_frame[row][x] == color)
            {
                count++;
            }
        }
    }
    return count;
}
int main(void)
{
    support_lcd_log_write("Before enabling");
    assert(s_writes == 0);
    assert(support_lcd_log_enable(true) == 0 && !s_blank);
    assert(pixels(0, 0x07ff) > 0 && pixels(20, 0xffff) > 0);
    assert(support_lcd_log_clear() == 0);
    support_lcd_log_write("PASS A");
    assert(pixels(20, 0x07e0) > 0);
    support_lcd_log_write("FAIL A");
    assert(pixels(40, 0xf800) > 0);
    support_lcd_log_suspend(true);
    unsigned int before = s_writes;
    support_lcd_log_write("Suspended line");
    assert(s_writes == before);
    support_lcd_log_suspend(false);
    assert(s_writes > before && pixels(60, 0xffff) > 0);
    assert(support_lcd_log_clear() == 0);
    for (unsigned int i = 0; i < 35; i++)
    {
        char line[32];
        snprintf(line, sizeof(line), "Line %u", i);
        support_lcd_log_write(line);
    }
    memcpy(s_last_line, s_frame + 580, sizeof(s_last_line));
    assert(support_lcd_log_clear() == 0);
    support_lcd_log_write("Line 34");
    assert(memcmp(s_last_line, s_frame + 20, sizeof(s_last_line)) == 0);
    assert(support_lcd_log_clear() == 0);
    char long_line[131];
    memset(long_line, 'A', 130);
    long_line[130] = 0;
    support_lcd_log_write(long_line);
    assert(pixels(20, 0xffff) > 0 && pixels(40, 0xffff) > 0 && pixels(60, 0xffff) > 0);
    assert(pixels(80, 0xffff) == 0);
    assert(support_lcd_log_enable(false) == 0 && s_blank);
    before = s_writes;
    support_lcd_log_write("off");
    assert(s_writes == before);
    s_error = -EIO;
    assert(support_lcd_log_enable(true) == -EIO);
    s_error = 0;
    before = s_writes;
    support_lcd_log_write("failed display stays disabled");
    assert(s_writes == before);
    assert(support_lcd_log_enable(true) == 0);
    puts("PASS: LCD log colors, font, wrap, scroll, suspend, clear and failure isolation");
    return 0;
}
