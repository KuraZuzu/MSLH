#include "mslh_stm32_hal.h"
#include "stm32f4xx_hal_uart.h"

// Override these on the application target with target_compile_definitions().
#ifndef MSLH_PRINTF_UART_HANDLE
#define MSLH_PRINTF_UART_HANDLE huart2
#endif

#ifndef MSLH_PRINTF_UART_TIMEOUT_MS
#define MSLH_PRINTF_UART_TIMEOUT_MS 100U
#endif

extern "C" {

extern UART_HandleTypeDef MSLH_PRINTF_UART_HANDLE;

// Used by both CubeMX's newlib _write() and Picolibc starm_putc().
int __io_putchar(int ch)
{
    uint8_t data = static_cast<uint8_t>(ch);
    const HAL_StatusTypeDef status = HAL_UART_Transmit(
        &MSLH_PRINTF_UART_HANDLE, &data, 1, MSLH_PRINTF_UART_TIMEOUT_MS);

    return status == HAL_OK ? ch : -1;
}

} // extern "C"
