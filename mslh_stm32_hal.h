#ifndef MSLH_STM32_HAL_H
#define MSLH_STM32_HAL_H

#include <cstdint>

#ifdef USE_HAL_DRIVER
#include "stm32f4xx_hal.h"
#else
#include "stm32f4xx_hal_def.h"
#include "stm32f4xx_hal_dma.h"
#include "stm32f4xx_hal_adc.h"
#include "stm32f4xx_hal_flash.h"
#include "stm32f4xx_hal_gpio.h"
#include "stm32f4xx_hal_spi.h"
#include "stm32f4xx_hal_tim.h"
#include "stm32f4xx_hal_tim_ex.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

void HAL_Delay(uint32_t Delay);
void Error_Handler(void);

#ifdef __cplusplus
}
#endif

#endif // MSLH_STM32_HAL_H
