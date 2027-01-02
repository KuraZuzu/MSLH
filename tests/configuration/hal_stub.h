#ifndef CONFIGURATION_TEST_HAL_STUB_H
#define CONFIGURATION_TEST_HAL_STUB_H

// Preincluded into the real library sources; no production test branches.
#define MSLH_STM32_HAL_H
#include <cstdint>

enum HAL_StatusTypeDef { HAL_OK, HAL_ERROR };
enum GPIO_PinState { GPIO_PIN_RESET, GPIO_PIN_SET };
struct GPIO_TypeDef {};
struct ADC_HandleTypeDef {};
struct TIM_TypeDef {
    uint32_t CNT = 0;
    uint32_t ARR = 65535;
    uint32_t compare = 0;
    bool enabled = false;
};
struct TIM_HandleTypeDef {
    TIM_TypeDef* Instance = nullptr;
    struct { uint32_t Period = 1000; } Init;
};
inline uint32_t test_primask = 0;
inline unsigned pwm_starts = 0, encoder_starts = 0, adc_starts = 0, hardware_writes = 0;
inline uint32_t __get_PRIMASK() { return test_primask; }
inline void __disable_irq() { test_primask = 1; }
inline void __set_PRIMASK(uint32_t value) { test_primask = value; }
inline void testSetCompare(TIM_HandleTypeDef* timer, uint32_t value) {
    ++hardware_writes;
    timer->Instance->compare = value;
}
#define __HAL_TIM_SET_COMPARE(timer, channel, value) testSetCompare(timer, static_cast<uint32_t>(value))
#define __HAL_TIM_GET_AUTORELOAD(timer) ((timer)->Instance->ARR)
#define __HAL_TIM_SET_COUNTER(timer, value) ((timer)->Instance->CNT = (value))
#define __HAL_TIM_GET_COUNTER(timer) ((timer)->Instance->CNT)
inline constexpr uint32_t TIM_CHANNEL_ALL = 0xffff;
HAL_StatusTypeDef HAL_TIM_PWM_Start(TIM_HandleTypeDef*, uint32_t);
HAL_StatusTypeDef HAL_TIM_PWM_Stop(TIM_HandleTypeDef*, uint32_t);
HAL_StatusTypeDef HAL_TIM_Encoder_Start(TIM_HandleTypeDef*, uint32_t);
HAL_StatusTypeDef HAL_TIM_Encoder_Stop(TIM_HandleTypeDef*, uint32_t);
void HAL_GPIO_WritePin(GPIO_TypeDef*, uint16_t, GPIO_PinState);
void HAL_GPIO_TogglePin(GPIO_TypeDef*, uint16_t);

#endif
