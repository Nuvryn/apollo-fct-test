#ifndef TEST_LVGL_H
#define TEST_LVGL_H
#include <stdint.h>
typedef struct lv_draw_unit lv_draw_unit_t;
typedef struct { int unused; } lv_draw_task_t;
struct lv_draw_unit {
    lv_draw_unit_t *next;
    const char *name;
    int32_t (*evaluate_cb)(lv_draw_unit_t *, lv_draw_task_t *);
};
typedef struct { struct { lv_draw_unit_t *unit_head; } draw_info; } test_lv_global_t;
extern test_lv_global_t test_lv_global;
#define LV_GLOBAL_DEFAULT() (&test_lv_global)
#endif
