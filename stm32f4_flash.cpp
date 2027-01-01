#include "stm32f4_flash.h"

#include "mslh_stm32_hal.h"

namespace mslh {
namespace {
bool contains(uint32_t address, size_t size) {
    const uint32_t capacity = uint32_t(*reinterpret_cast<volatile const uint16_t*>(FLASHSIZE_BASE)) * 1024u;
    return address >= FLASH_BASE && address - FLASH_BASE <= capacity &&
        size <= capacity - (address - FLASH_BASE);
}
}

bool Stm32F4Flash::read(uint32_t address, uint8_t* data, size_t size) {
    if ((data == nullptr && size != 0) || !contains(address, size)) return false;
    const auto* source = reinterpret_cast<volatile const uint8_t*>(address);
    for (size_t i = 0; i < size; ++i) data[i] = source[i];
    return true;
}

bool Stm32F4Flash::beginWrite() {
    if (HAL_FLASH_Unlock() != HAL_OK) return false;
    __HAL_FLASH_CLEAR_FLAG(FLASH_FLAG_EOP | FLASH_FLAG_OPERR | FLASH_FLAG_WRPERR |
                          FLASH_FLAG_PGAERR | FLASH_FLAG_PGPERR | FLASH_FLAG_PGSERR);
    return true;
}

void Stm32F4Flash::endWrite() { HAL_FLASH_Lock(); }

bool Stm32F4Flash::eraseSector(uint32_t sector, uint32_t voltage_range) {
    if (!IS_FLASH_SECTOR(sector) || !IS_VOLTAGERANGE(voltage_range)) return false;
    FLASH_EraseInitTypeDef erase = {};
    erase.TypeErase = FLASH_TYPEERASE_SECTORS;
    erase.Sector = sector;
    erase.NbSectors = 1;
    erase.VoltageRange = voltage_range;
    uint32_t error = 0;
    return HAL_FLASHEx_Erase(&erase, &error) == HAL_OK;
}

bool Stm32F4Flash::programWord(uint32_t address, uint32_t value) {
    if (address % 4 != 0 || !contains(address, 4)) return false;
    if (HAL_FLASH_Program(FLASH_TYPEPROGRAM_WORD, address, value) != HAL_OK) return false;
    // Make subsequent verification observe the newly programmed flash.
    const bool cache_enabled = (FLASH->ACR & FLASH_ACR_DCEN) != 0;
    if (cache_enabled) __HAL_FLASH_DATA_CACHE_DISABLE();
    __HAL_FLASH_DATA_CACHE_RESET();
    if (cache_enabled) __HAL_FLASH_DATA_CACHE_ENABLE();
    return true;
}

}  // namespace mslh
