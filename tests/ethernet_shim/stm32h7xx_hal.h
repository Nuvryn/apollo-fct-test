#ifndef ETH_TEST_HAL_H
#define ETH_TEST_HAL_H
#include <stdint.h>
#define ETH_RX_DESC_CNT 4
#define ETH_TX_DESC_CNT 4
typedef struct { uint32_t DESC0, DESC1, DESC2, DESC3, BackupAddr0, BackupAddr1; } ETH_DMADescTypeDef;
typedef struct { uint8_t *MACAddr; uint32_t MediaInterface; ETH_DMADescTypeDef *RxDesc, *TxDesc; uint32_t RxBuffLen; } ETH_InitTypeDef;
typedef struct { void *Instance; ETH_InitTypeDef Init; } ETH_HandleTypeDef;
typedef struct ETH_Buffer { uint8_t *buffer; uint32_t len; struct ETH_Buffer *next; } ETH_BufferTypeDef;
typedef struct { uint32_t Attributes, ChecksumCtrl, CRCPadCtrl, Length; ETH_BufferTypeDef *TxBuffer; void *pData; } ETH_TxPacketConfigTypeDef;
typedef struct { uint32_t Speed, DuplexMode, ChecksumOffload, LoopbackMode, DropTCPIPChecksumErrorPacket, ForwardRxErrorPacket, ForwardRxUndersizedGoodPacket; } ETH_MACConfigTypeDef;
typedef struct { uint32_t PromiscuousMode, ReceiveAllMode, PassAllMulticast, BroadcastFilter; } ETH_MACFilterConfigTypeDef;
typedef struct { uint32_t Mode, Pull, Speed, Alternate, Pin; } GPIO_InitTypeDef;
typedef enum { HAL_OK, HAL_ERROR } HAL_StatusTypeDef;
typedef struct { uint32_t MACCR, DMACSR, DMACRCR, MMCRUPGR, MMCRCRCEPR, MMCRAEPR, MTLRQMPOCR, MACPFR; } ETH_TestRegisters;
static ETH_TestRegisters s_test_eth_regs;
#define ETH (&s_test_eth_regs)
#define GPIOA ((void *) 2)
#define GPIOB ((void *) 3)
#define GPIOC ((void *) 4)
#define GPIOG ((void *) 5)
#define GPIO_MODE_AF_PP 1
#define GPIO_NOPULL 0
#define GPIO_SPEED_FREQ_VERY_HIGH 3
#define GPIO_AF11_ETH 11
#define GPIO_PIN_1 (1U << 1)
#define GPIO_PIN_2 (1U << 2)
#define GPIO_PIN_4 (1U << 4)
#define GPIO_PIN_5 (1U << 5)
#define GPIO_PIN_7 (1U << 7)
#define GPIO_PIN_11 (1U << 11)
#define GPIO_PIN_13 (1U << 13)
#define GPIO_PIN_14 (1U << 14)
#define ETH_TX_PACKETS_FEATURES_CSUM 1
#define ETH_TX_PACKETS_FEATURES_CRCPAD 2
#define ETH_CHECKSUM_DISABLE 0
#define ETH_CRC_PAD_INSERT 1
#define ETH_SPEED_100M 100
#define ETH_SPEED_10M 10
#define ETH_FULLDUPLEX_MODE 1
#define ETH_HALFDUPLEX_MODE 0
#define HAL_ETH_RMII_MODE 1
#define DISABLE 0
#define ENABLE 1
#define __HAL_RCC_GPIOA_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_GPIOB_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_GPIOC_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_GPIOG_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_SYSCFG_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_D2SRAM3_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_ETH1MAC_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_ETH1TX_CLK_ENABLE() ((void) 0)
#define __HAL_RCC_ETH1RX_CLK_ENABLE() ((void) 0)
void test_eth_reset(void);
#define __HAL_RCC_ETH1MAC_FORCE_RESET() test_eth_reset()
#define __HAL_RCC_ETH1MAC_RELEASE_RESET() ((void) 0)
#define __DSB() ((void) 0)
void HAL_GPIO_Init(void *port, GPIO_InitTypeDef *pins);
uint32_t HAL_GetUIDw0(void);
uint32_t HAL_GetUIDw1(void);
uint32_t HAL_GetUIDw2(void);
uint32_t HAL_ETH_GetError(ETH_HandleTypeDef *handle);
uint32_t HAL_ETH_GetDMAError(ETH_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ETH_Init(ETH_HandleTypeDef *handle);
void HAL_ETH_SetMDIOClockRange(ETH_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ETH_ReadPHYRegister(ETH_HandleTypeDef *handle, uint32_t address, uint32_t reg, uint32_t *value);
HAL_StatusTypeDef HAL_ETH_WritePHYRegister(ETH_HandleTypeDef *handle, uint32_t address, uint32_t reg, uint32_t value);
void HAL_ETH_GetMACConfig(ETH_HandleTypeDef *handle, ETH_MACConfigTypeDef *config);
HAL_StatusTypeDef HAL_ETH_SetMACConfig(ETH_HandleTypeDef *handle, ETH_MACConfigTypeDef *config);
HAL_StatusTypeDef HAL_ETH_Start(ETH_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ETH_Stop(ETH_HandleTypeDef *handle);
HAL_StatusTypeDef HAL_ETH_SetMACFilterConfig(ETH_HandleTypeDef *handle, const ETH_MACFilterConfigTypeDef *filter);
HAL_StatusTypeDef HAL_ETH_GetRxDataErrorCode(const ETH_HandleTypeDef *handle, uint32_t *errors);
HAL_StatusTypeDef HAL_ETH_ReadData(ETH_HandleTypeDef *handle, void **data);
HAL_StatusTypeDef HAL_ETH_Transmit(ETH_HandleTypeDef *handle, ETH_TxPacketConfigTypeDef *config, uint32_t timeout);
HAL_StatusTypeDef HAL_ETH_ReleaseTxPacket(ETH_HandleTypeDef *handle);
#endif
