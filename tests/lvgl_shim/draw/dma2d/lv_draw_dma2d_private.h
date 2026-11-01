#include <stdint.h>
#define LV_DRAW_DMA2D_OUTPUT_CF_RGB565 2U
typedef struct {
    uint32_t output_cf, w, h, output_offset;
    void *output_address;
} lv_draw_dma2d_configuration_t;
