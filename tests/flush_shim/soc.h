#include <stdint.h>
typedef struct {
    volatile uint32_t CR, ISR, IFCR, OPFCCR, FGPFCCR, FGMAR, FGOR, OMAR, OOR, NLR;
} flush_test_regs_t;
extern flush_test_regs_t flush_regs;
#define DMA2D (&flush_regs)
#define DMA2D_IRQn 90U
#define DMA2D_CR_START 1U
#define DMA2D_CR_TCIE 2U
#define DMA2D_CR_TEIE 4U
#define DMA2D_CR_CEIE 8U
#define DMA2D_ISR_TCIF 2U
#define DMA2D_ISR_TEIF 1U
#define DMA2D_ISR_CEIF 32U
#define DMA2D_NLR_PL_Pos 16U
void test_flush_reset(void);
void test_pending_clear(unsigned int irq);
#define NVIC_ClearPendingIRQ(irq) test_pending_clear(irq)
#define __HAL_RCC_DMA2D_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_DMA2D_FORCE_RESET() test_flush_reset()
#define __HAL_RCC_DMA2D_RELEASE_RESET() ((void) 0)
#define __DSB() ((void) 0)
