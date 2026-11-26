/** @file hal_display_runtime.c @brief LTDC adapter with driver-owned SDRAM framebuffer. */
#include <errno.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include "hal/hal_display.h"

static const struct device *const s_display = DEVICE_DT_GET(DT_NODELABEL(ltdc));

/**
 * @brief Require initialized SDRAM/LTDC and the resolution/RGB565 format expected by tests.
 * @return 0 if supported, -ENODEV if a device is unavailable, or -ENOTSUP for mismatched caps.
 * @note No parameters. Reads driver capabilities without allocating or replacing the framebuffer.
 */
int hal_display_ready(void)
{
    struct display_capabilities caps;
    if (!device_is_ready(DEVICE_DT_GET(DT_NODELABEL(sdram))) || !device_is_ready(s_display))
    {
        return -ENODEV;
    }
    display_get_capabilities(s_display, &caps);
    return caps.x_resolution == HAL_DISPLAY_WIDTH && caps.y_resolution == HAL_DISPLAY_HEIGHT &&
                   caps.current_pixel_format == PIXEL_FORMAT_RGB_565
               ? 0
               : -ENOTSUP;
}

/**
 * @brief Control the panel's blanking/backlight through the initialized display driver.
 * @param[in] blank true to blank, false to show the current framebuffer.
 * @return Readiness or native blanking status; called by the exclusive display owner.
 */
int hal_display_blanking(bool blank)
{
    int result = hal_display_ready();
    return result != 0 ? result : (blank ? display_blanking_on(s_display) : display_blanking_off(s_display));
}

/**
 * @brief Copy one complete RGB565 row into the driver-owned framebuffer.
 * @param[in] y Destination row; pixels holds count pixels, which must equal panel width.
 * @return 0 or a bounds, readiness or native display-write error.
 * @note Synchronous worker operation; the caller can reuse its source after return.
 */
int hal_display_write_row(uint16_t y, const uint16_t *pixels, uint16_t count)
{
    struct display_buffer_descriptor desc = {
        .buf_size = (size_t) count * sizeof(*pixels), .width = count, .height = 1, .pitch = count};
    if (pixels == NULL || count != HAL_DISPLAY_WIDTH || y >= HAL_DISPLAY_HEIGHT)
    {
        return -EINVAL;
    }
    int result = hal_display_ready();
    return result != 0 ? result : display_write(s_display, 0, y, &desc, pixels);
}
