#include "mslh.h"

// A consuming board supplies the geometry, linker reservation, and HAL driver.
struct BoardFlash {
    static constexpr uint32_t SLOT_BYTES = 128u * 1024u;
    bool read(uint32_t offset, uint8_t* data, size_t size) const;
    bool beginWrite();
    void endWrite();
    bool erase(unsigned slot);
    bool programWord(uint32_t offset, uint32_t word);
};

bool flash_api_consumer(BoardFlash& flash) {
    mslh::FlashFileStore<BoardFlash> store(flash);
    if (!store.save("status.txt", [](auto& writer) {
        constexpr char text[] = "robot stopped\n";
        return writer.append(text, sizeof(text) - 1);
    })) return false;
    const mslh::FlashFileInfo info = store.latest();
    uint8_t byte = 0;
    return info.valid && info.name[0] == 's' && store.readPayload(info, 0, &byte, 1);
}

bool flash_hal_api_consumer(uint32_t address) {
    if (!mslh::Stm32F4Flash::beginWrite()) return false;
    const bool ok = mslh::Stm32F4Flash::eraseSector(FLASH_SECTOR_6, FLASH_VOLTAGE_RANGE_3) &&
        mslh::Stm32F4Flash::programWord(address, 0x12345678u);
    mslh::Stm32F4Flash::endWrite();
    uint8_t bytes[4] = {};
    return ok && mslh::Stm32F4Flash::read(address, bytes, sizeof(bytes));
}
