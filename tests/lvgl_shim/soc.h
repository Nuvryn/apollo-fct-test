#include "../dma2d_shim/soc.h"
#define DMA2D_IRQn 90
void test_irq_disable(int irq);
#define NVIC_DisableIRQ(irq) test_irq_disable(irq)
