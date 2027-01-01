#ifndef MSLH_STM32F4_FLASH_H
#define MSLH_STM32F4_FLASH_H

#include <cstddef>
#include <cstdint>

namespace mslh {

// Low-level STM32F4 HAL operations. The application must reserve its sectors in
// the linker script and restrict access to that region. Use only while idle,
// outside ISRs; erase/program can stall instruction fetches from internal flash.
// Word programming requires a 2.7--3.6 V MCU supply.
class Stm32F4Flash {
public:
    static bool read(uint32_t address, uint8_t* data, size_t size);
    static bool beginWrite();
    static void endWrite();
    static bool eraseSector(uint32_t sector, uint32_t voltage_range);
    static bool programWord(uint32_t address, uint32_t value);
};

}  // namespace mslh

#endif
