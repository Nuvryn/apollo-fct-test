/** @file lvgl_flush_dma_tests.c @brief IRQ ownership, strides, cache edges and timeout lifecycle. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <soc.h>
#include "hal/hal_display.h"
#include "support/lvgl_flush_dma.h"

const struct device test_display = {0};
flush_test_regs_t flush_regs;
static uint16_t s_frame[1024 * 600] __attribute__((aligned(32)));
static uint16_t s_pixels[64] __attribute__((aligned(32)));
static const uint16_t *s_source;
static void (*s_handler)(const void *);
static const void *s_arg;
static unsigned int s_prepare, s_invalidate, s_resets, s_clear;
static int s_mode, s_ready_error, s_cache_error;
static bool s_enabled, s_no_frame;
int hal_display_ready(void) { return s_ready_error; }
void *display_get_framebuffer(const struct device *device)
{
    assert(device == &test_display);
    return s_no_frame ? NULL : s_frame;
}
void test_connect(void (*handler)(const void *), const void *arg) { s_handler = handler; s_arg = arg; }
void irq_enable(unsigned int irq) { assert(irq == 90U); s_enabled = true; }
void irq_disable(unsigned int irq) { assert(irq == 90U); s_enabled = false; }
void test_pending_clear(unsigned int irq) { assert(irq == 90U); s_clear++; }
void test_flush_reset(void) { memset(&flush_regs, 0, sizeof(flush_regs)); s_resets++; }
void k_sem_reset(struct k_sem *sem) { sem->count = 0; }
void k_sem_give(struct k_sem *sem) { sem->count = 1; }
int sys_cache_data_flush_range(void *address, size_t size)
{
    assert((uintptr_t) address % 32U == 0U && size % 32U == 0U);
    s_source = address;
    return s_cache_error;
}
int sys_cache_data_flush_and_invd_range(void *address, size_t size)
{
    assert((uintptr_t) address % 32U == 0U && size == 32U);
    s_prepare++;
    return s_cache_error;
}
int sys_cache_data_invd_range(void *address, size_t size)
{
    assert((uintptr_t) address % 32U == 0U && size == 32U);
    assert(!s_enabled && DMA2D->CR == 0U);
    s_invalidate++;
    return s_cache_error;
}
static void complete(void)
{
    assert(s_enabled && s_handler != NULL);
    if (s_mode == 2 || s_mode == 3)
    {
        DMA2D->ISR = s_mode == 2 ? (DMA2D_ISR_TEIF | DMA2D_ISR_TCIF) : DMA2D_ISR_CEIF;
    }
    else
    {
        size_t offset = (uint32_t) (DMA2D->OMAR - (uint32_t) (uintptr_t) s_frame) / 2U;
        unsigned int width = DMA2D->NLR >> 16, height = DMA2D->NLR & 0xffffU;
        assert(DMA2D->FGOR == 0U && DMA2D->OOR == 1024U - width);
        assert(DMA2D->OPFCCR == 2U && DMA2D->FGPFCCR == 2U);
        assert(DMA2D->FGMAR == (uint32_t) (uintptr_t) s_source);
        for (unsigned int y = 0; y < height; y++)
        {
            memcpy(s_frame + offset + y * 1024, s_source + y * width, width * 2U);
        }
        DMA2D->CR &= ~DMA2D_CR_START;
        DMA2D->ISR = DMA2D_ISR_TCIF;
    }
    s_handler(s_arg);
}
int k_sem_take(struct k_sem *sem, int timeout)
{
    assert(timeout == 100);
    if (s_mode == 1) { return -EAGAIN; }
    if (sem->count == 0U) { complete(); }
    assert(sem->count == 1U);
    sem->count = 0;
    return 0;
}
int main(void)
{
    assert(support_lvgl_flush_wait() == -EALREADY);
    assert(support_lvgl_flush_start(0, 0, 0, 1, s_pixels) == -EINVAL);
    assert(support_lvgl_flush_start(1023, 0, 7, 1, s_pixels) == -EINVAL);
    assert(support_lvgl_flush_start(0, 599, 7, 3, s_pixels) == -EINVAL);
    assert(support_lvgl_flush_start(0, 0, 7, 3, s_pixels + 1) == -EINVAL);
    for (unsigned int i = 0; i < 64U; i++) { s_pixels[i] = (uint16_t) (i + 123U); }
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == 0);
    assert(s_prepare == 3U && s_invalidate == 0U && s_resets == 1U);
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == -EBUSY);
    complete(); /* Interrupt can arrive before the worker starts waiting. */
    assert(support_lvgl_flush_wait() == 0);
    for (unsigned int y = 0; y < 3U; y++)
    {
        assert(memcmp(s_frame + (4 + y) * 1024 + 5, s_pixels + y * 7, 14) == 0);
        assert(s_frame[(4 + y) * 1024 + 4] == 0U && s_frame[(4 + y) * 1024 + 12] == 0U);
    }
    assert(s_invalidate == 3U && s_resets == 2U && s_clear == 2U);
    for (int mode = 1; mode <= 3; mode++)
    {
        s_mode = mode;
        assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == 0);
        assert(support_lvgl_flush_wait() == (mode == 1 ? -ETIMEDOUT : -EIO));
        assert(!s_enabled && DMA2D->CR == 0U);
    }
    s_mode = 0;
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == 0 && support_lvgl_flush_wait() == 0);
    s_cache_error = -ENOTSUP;
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == -ENOTSUP);
    s_cache_error = 0;
    s_ready_error = -ENODEV;
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == -ENODEV);
    s_ready_error = 0; s_no_frame = true;
    assert(support_lvgl_flush_start(5, 4, 7, 3, s_pixels) == -ENODEV);
    puts("PASS: partial strides, cache boundaries, early IRQ, timeout/errors and reuse");
    return 0;
}
