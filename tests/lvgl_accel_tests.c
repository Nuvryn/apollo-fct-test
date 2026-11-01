/** @file lvgl_accel_tests.c @brief Native adapter selection, cache edges and bounded failures. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <lvgl.h>
#include <soc.h>
#include <draw/dma2d/lv_draw_dma2d_private.h>
#include "support/lvgl_accel.h"

test_lv_global_t test_lv_global;
test_dma_regs_t test_regs;
static int s_mode, s_cache_error;
static int64_t s_time;
static unsigned int s_started, s_resets, s_evaluations;
static uintptr_t s_cache_first;
static size_t s_cache_size;
static int32_t fake_evaluate(lv_draw_unit_t *unit, lv_draw_task_t *task)
{
    assert(unit != NULL && task != NULL);
    s_evaluations++;
    return 7;
}
void test_irq_disable(int irq) { assert(irq == DMA2D_IRQn); }
void test_dma_reset(void) { memset(&test_regs, 0, sizeof(test_regs)); s_resets++; }
int64_t k_uptime_get(void) { return s_time; }
void k_busy_wait(uint32_t us)
{
    assert(us == 1U);
    s_time++;
    if (s_mode == 1) { return; }
    if (s_mode == 2) { DMA2D->ISR = DMA2D_ISR_TEIF; return; }
    DMA2D->CR = 0;
    DMA2D->ISR = s_mode == 3 ? DMA2D_ISR_CEIF : DMA2D_ISR_TCIF;
}
int sys_cache_data_flush_and_invd_range(void *address, size_t size)
{
    s_cache_first = (uintptr_t) address;
    s_cache_size = size;
    assert(s_cache_first % 32U == 0U && size % 32U == 0U);
    return s_cache_error;
}
void __real_lv_draw_dma2d_configure_and_start_transfer(const lv_draw_dma2d_configuration_t *conf)
{
    assert(conf != NULL && s_cache_size != 0U);
    s_started++;
    DMA2D->CR = DMA2D_CR_START;
}
void __wrap_lv_draw_dma2d_configure_and_start_transfer(const lv_draw_dma2d_configuration_t *conf);
int main(void)
{
    assert(support_lvgl_accel_select(true) == -ENODEV);
    lv_draw_unit_t unit = {.name = "DMA2D", .evaluate_cb = fake_evaluate};
    lv_draw_task_t task = {0};
    test_lv_global.draw_info.unit_head = &unit;
    assert(support_lvgl_accel_select(false) == 0);
    assert(unit.evaluate_cb(&unit, &task) == 0 && s_evaluations == 0U);
    assert(support_lvgl_accel_select(true) == 0);
    assert(unit.evaluate_cb(&unit, &task) == 7 && s_evaluations == 1U);
    lv_draw_dma2d_configuration_t conf = {
        .output_cf = 2, .w = 10, .h = 3, .output_offset = 1014,
        .output_address = (void *) (uintptr_t) 0xc0000002U};
    __wrap_lv_draw_dma2d_configure_and_start_transfer(&conf);
    assert(s_cache_first == 0xc0000000U && s_cache_size == 6176U);
    assert(support_lvgl_accel_transfers() == 1U && s_started == 1U);
    assert(support_lvgl_accel_error() == 0 && DMA2D->CR == 0U && s_resets == 2U);
    for (int mode = 1; mode <= 3; mode++)
    {
        support_lvgl_accel_reset_stats();
        s_mode = mode;
        s_time = 0;
        __wrap_lv_draw_dma2d_configure_and_start_transfer(&conf);
        assert(support_lvgl_accel_error() == (mode == 1 ? -ETIMEDOUT : -EIO));
        assert(DMA2D->CR == 0U && s_time <= 100);
        assert(unit.evaluate_cb(&unit, &task) == 0);
    }
    support_lvgl_accel_reset_stats();
    s_cache_error = -ENOTSUP;
    unsigned int before = s_started;
    __wrap_lv_draw_dma2d_configure_and_start_transfer(&conf);
    assert(support_lvgl_accel_error() == -ENOTSUP && s_started == before);
    assert(support_lvgl_accel_transfers() == 0U && DMA2D->CR == 0U);
    support_lvgl_accel_reset_stats();
    s_cache_error = 0;
    s_mode = 0;
    __wrap_lv_draw_dma2d_configure_and_start_transfer(&conf);
    assert(support_lvgl_accel_error() == 0 && support_lvgl_accel_transfers() == 1U);
    assert(support_lvgl_accel_select(false) == 0 && unit.evaluate_cb(&unit, &task) == 0);
    puts("PASS: native unit gating, cache tail, completion/errors/timeout and reuse");
    return 0;
}
