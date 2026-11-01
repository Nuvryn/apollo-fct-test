/** @file lcd_log.c @brief ASCII LCD mirror with a bounded scrolling history. */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include "hal/hal_display.h"
#include "support/lcd_log.h"
#include "third_party/fonts/unscii_ascii.h"

#define LCD_LOG_COLUMNS 64U
#define LCD_LOG_LINES 29U
#define LCD_LOG_CELL_HEIGHT 20U
K_MUTEX_DEFINE(s_log_lock);
static char s_lines[LCD_LOG_LINES][LCD_LOG_COLUMNS + 1U];
static uint16_t s_colors[LCD_LOG_LINES];
static uint16_t s_row[HAL_DISPLAY_WIDTH];
static unsigned int s_count;
static bool s_enabled;
static bool s_suspended;

static int lcd_log_line(unsigned int line, const char *text, uint16_t color)
{
    size_t length = strlen(text);
    for (unsigned int y = 0; y < LCD_LOG_CELL_HEIGHT; y++)
    {
        for (unsigned int x = 0; x < HAL_DISPLAY_WIDTH; x++)
        {
            unsigned int col = x / 16U;
            unsigned char ch = col < length ? (unsigned char) text[col] : ' ';
            if (ch < 32U || ch > 126U)
            {
                ch = '?';
            }
            bool set = (s_unscii_ascii[ch - 32U][y / 2U] & (0x80U >> ((x % 16U) / 2U))) != 0U;
            s_row[x] = set ? color : 0;
        }
        int result = hal_display_write_row((uint16_t) (line * LCD_LOG_CELL_HEIGHT + y), s_row, HAL_DISPLAY_WIDTH);
        if (result != 0)
        {
            return result;
        }
    }
    return 0;
}
static int lcd_log_redraw(void)
{
    int result = hal_display_ready();
    if (result == 0)
    {
        result = lcd_log_line(0, "APOLLO FCT LOG / USART1 commands remain active", 0x07ff);
    }
    for (unsigned int idx = 0; result == 0 && idx < LCD_LOG_LINES; idx++)
    {
        result = lcd_log_line(idx + 1U, idx < s_count ? s_lines[idx] : "", s_colors[idx]);
    }
    if (result == 0)
    {
        result = hal_display_blanking(false);
    }
    if (result != 0)
    {
        s_enabled = false;
    } /* Serial output must remain available. */
    return result;
}
int support_lcd_log_enable(bool enabled)
{
    (void) k_mutex_lock(&s_log_lock, K_FOREVER);
    s_enabled = enabled;
    int result = enabled && !s_suspended ? lcd_log_redraw() : 0;
    if (!enabled && !s_suspended)
    {
        result = hal_display_blanking(true);
    }
    (void) k_mutex_unlock(&s_log_lock);
    return result;
}
int support_lcd_log_clear(void)
{
    (void) k_mutex_lock(&s_log_lock, K_FOREVER);
    s_count = 0;
    int result = s_enabled && !s_suspended ? lcd_log_redraw() : 0;
    (void) k_mutex_unlock(&s_log_lock);
    return result;
}
void support_lcd_log_write(const char *text)
{
    if (text == NULL)
    {
        return;
    }
    (void) k_mutex_lock(&s_log_lock, K_FOREVER);
    uint16_t color = strstr(text, "FAIL") != NULL ? 0xf800U : (strstr(text, "PASS") != NULL ? 0x07e0U : 0xffffU);
    do
    {
        if (s_count == LCD_LOG_LINES)
        {
            memmove(s_lines, s_lines + 1, (LCD_LOG_LINES - 1U) * sizeof(s_lines[0]));
            memmove(s_colors, s_colors + 1, (LCD_LOG_LINES - 1U) * sizeof(s_colors[0]));
            s_count--;
        }
        unsigned int col = 0;
        while (*text != '\0' && *text != '\n' && col < LCD_LOG_COLUMNS)
        {
            if (*text != '\r')
            {
                s_lines[s_count][col++] = *text;
            }
            text++;
        }
        s_lines[s_count][col] = '\0';
        s_colors[s_count++] = color;
        if (*text == '\n')
        {
            text++;
        }
    } while (*text != '\0');
    if (s_enabled && !s_suspended)
    {
        (void) lcd_log_redraw();
    }
    (void) k_mutex_unlock(&s_log_lock);
}
void support_lcd_log_suspend(bool suspended)
{
    (void) k_mutex_lock(&s_log_lock, K_FOREVER);
    s_suspended = suspended;
    if (!suspended && s_enabled)
    {
        (void) lcd_log_redraw();
    }
    (void) k_mutex_unlock(&s_log_lock);
}
