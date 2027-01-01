#include "flash_file_store.h"

namespace {
struct FakeFlash {
    static constexpr uint32_t SLOT_BYTES = 256;
    uint8_t bytes[2 * SLOT_BYTES] = {};
    int words_left = -1;
    bool erase_fails = false;
    bool unlock_fails = false;
    bool locked = true;
    unsigned erase_count = 0;

    constexpr FakeFlash() {
        for (auto& byte : bytes) byte = 0xff;
    }
    constexpr bool read(uint32_t offset, uint8_t* out, size_t size) const {
        if (offset > sizeof(bytes) || size > sizeof(bytes) - offset) return false;
        for (size_t i = 0; i < size; ++i) out[i] = bytes[offset + i];
        return true;
    }
    constexpr bool beginWrite() {
        if (unlock_fails) return false;
        locked = false;
        return true;
    }
    constexpr void endWrite() { locked = true; }
    constexpr bool erase(unsigned slot) {
        if (locked || erase_fails || slot > 1) return false;
        ++erase_count;
        for (unsigned i = 0; i < SLOT_BYTES; ++i) bytes[slot * SLOT_BYTES + i] = 0xff;
        return true;
    }
    constexpr bool programWord(uint32_t offset, uint32_t value) {
        if (locked || words_left == 0 || offset % 4 || offset > sizeof(bytes) - 4) return false;
        if (words_left > 0) --words_left;
        for (unsigned i = 0; i < 4; ++i) {
            const uint8_t byte = static_cast<uint8_t>(value >> (i * 8));
            if ((bytes[offset + i] & byte) != byte) return false;
            bytes[offset + i] = byte;
        }
        return true;
    }
};
using Store = mslh::FlashFileStore<FakeFlash>;
constexpr char FIRST[] = "time_s,v\r\n0.020,0.1\r\n";
constexpr char SECOND[] = "time_s,v\r\n0.020,0.2\r\n";

constexpr bool save(Store& store, const char* data, size_t size, const char* name = "wheel_test.csv") {
    return store.save(name, [&](auto& writer) { return writer.append(data, size); });
}

constexpr bool sameName(const mslh::FlashFileInfo& info, const char* name) {
    for (size_t i = 0; i < mslh::FlashFileInfo::NAME_BYTES; ++i) {
        if (info.name[i] != name[i]) return false;
        if (name[i] == '\0') return true;
    }
    return false;
}

constexpr bool latestMatches(Store& store, const char* data, size_t size, uint32_t sequence) {
    const auto info = store.latest();
    if (!info.valid || info.size != size || info.sequence != sequence) return false;
    uint8_t readback[64] = {};
    if (size > sizeof(readback) || !store.readPayload(info, 0, readback, size)) return false;
    for (size_t i = 0; i < size; ++i) if (readback[i] != static_cast<uint8_t>(data[i])) return false;
    return true;
}

constexpr bool saveRebootAndAlternate() {
    FakeFlash flash;
    Store first_boot(flash);
    if (first_boot.latest().valid || !save(first_boot, FIRST, sizeof(FIRST) - 1)) return false;
    Store reboot(flash);
    if (!latestMatches(reboot, FIRST, sizeof(FIRST) - 1, 1) || !flash.locked) return false;
    if (!save(reboot, SECOND, sizeof(SECOND) - 1)) return false;
    if (!latestMatches(reboot, SECOND, sizeof(SECOND) - 1, 2)) return false;
    if (!reboot.inspect(0).valid || !reboot.inspect(1).valid) return false;
    return save(reboot, FIRST, sizeof(FIRST) - 1) &&
        latestMatches(reboot, FIRST, sizeof(FIRST) - 1, 3) && flash.locked;
}
static_assert(saveRebootAndAlternate(), "Saved files must survive reboot and alternate erase sectors");

constexpr bool interruptedWritesKeepPrevious() {
    // Interrupt every possible payload/header/commit word of the second save.
    for (int failure = 0; failure < 32; ++failure) {
        FakeFlash flash;
        Store store(flash);
        if (!save(store, FIRST, sizeof(FIRST) - 1)) return false;
        flash.words_left = failure;
        const bool ok = save(store, SECOND, sizeof(SECOND) - 1);
        Store reboot(flash);
        if (!flash.locked) return false;
        if (ok) {
            if (!latestMatches(reboot, SECOND, sizeof(SECOND) - 1, 2)) return false;
        } else if (!latestMatches(reboot, FIRST, sizeof(FIRST) - 1, 1)) return false;
    }
    return true;
}
static_assert(interruptedWritesKeepPrevious(), "Incomplete saves must never replace the last committed file");

constexpr bool failureAndCorruption() {
    FakeFlash flash;
    Store store(flash);
    if (!save(store, FIRST, sizeof(FIRST) - 1)) return false;
    flash.erase_fails = true;
    if (save(store, SECOND, sizeof(SECOND) - 1) || !flash.locked) return false;
    flash.erase_fails = false;
    char too_large[Store::PAYLOAD_CAPACITY + 1] = {};
    if (save(store, too_large, sizeof(too_large)) || !flash.locked) return false;
    if (!latestMatches(store, FIRST, sizeof(FIRST) - 1, 1)) return false;
    if (!save(store, SECOND, sizeof(SECOND) - 1)) return false;
    // Damage latest payload: old slot must still be selected.
    flash.bytes[FakeFlash::SLOT_BYTES + Store::HEADER_BYTES] ^= 1;
    if (!latestMatches(store, FIRST, sizeof(FIRST) - 1, 1)) return false;
    // Damage old metadata: neither record should be accepted now.
    flash.bytes[8] ^= 1;
    return !store.latest().valid;
}
static_assert(failureAndCorruption(), "Erase/size errors and corrupted metadata/payload must be rejected");

constexpr bool paddingAndBounds() {
    FakeFlash flash;
    Store store(flash);
    if (!save(store, "abc", 3)) return false;
    if (flash.bytes[Store::HEADER_BYTES + 3] != 0xff) return false;
    const auto info = store.latest();
    uint8_t byte = 0;
    if (store.readPayload(info, info.size, &byte, 1)) return false;
    if (save(store, "", 0)) return false;
    return latestMatches(store, "abc", 3, 1);
}
static_assert(paddingAndBounds(), "Word padding must not become part of the file or exceed its bounds");

constexpr bool arbitraryContentsAndNames() {
    FakeFlash flash;
    Store store(flash);
    constexpr char text[] = "robot stopped\nvoltage=3.3\n";
    if (!save(store, text, sizeof(text) - 1, "status.txt")) return false;
    Store reboot(flash);
    if (!sameName(reboot.latest(), "status.txt") ||
        !latestMatches(reboot, text, sizeof(text) - 1, 1)) return false;
    // Embedded NUL and high bytes must be preserved, independent of extension.
    constexpr char binary[] = {'\0', '\x01', '\x7f', '\x80', '\xff', '\0'};
    if (!store.save("map.bin", [&](auto& writer) {
        return writer.append(binary, 1) && writer.append(binary + 1, 2) &&
            writer.append(binary + 3, sizeof(binary) - 3);
    })) return false;
    return sameName(reboot.latest(), "map.bin") &&
        latestMatches(reboot, binary, sizeof(binary), 2) && flash.locked;
}
static_assert(arbitraryContentsAndNames(), "TXT and binary files must retain names and exact bytes after reboot");

constexpr bool invalidInputKeepsPrevious() {
    FakeFlash flash;
    Store store(flash);
    if (!save(store, FIRST, sizeof(FIRST) - 1)) return false;
    char name[mslh::FlashFileInfo::NAME_BYTES + 1] = {};
    for (size_t i = 0; i < sizeof(name) - 1; ++i) name[i] = 'x';
    const unsigned erases = flash.erase_count;
    if (save(store, "x", 1, name) || save(store, "x", 1, "") || save(store, "x", 1, nullptr)) return false;
    if (flash.erase_count != erases || !flash.locked) return false;
    flash.unlock_fails = true;
    if (save(store, "x", 1) || flash.erase_count != erases || !flash.locked) return false;
    flash.unlock_fails = false;
    if (store.save("bad.txt", [](auto& writer) { writer.append("partial", 7); return false; }) || !flash.locked) return false;
    if (save(store, nullptr, 1) || !flash.locked) return false;
    if (!latestMatches(store, FIRST, sizeof(FIRST) - 1, 1)) return false;
    if (store.readPayload(store.latest(), 0, nullptr, 1)) return false;
    // Longest supported name must be accepted without truncation.
    name[mslh::FlashFileInfo::NAME_BYTES - 1] = '\0';
    return save(store, "x", 1, name) && sameName(store.latest(), name) && flash.locked;
}
static_assert(invalidInputKeepsPrevious(), "Invalid input and producer/unlock failure must preserve the previous file");

constexpr bool fullCapacity() {
    FakeFlash flash;
    Store store(flash);
    char payload[Store::PAYLOAD_CAPACITY] = {};
    for (size_t i = 0; i < sizeof(payload); ++i) payload[i] = static_cast<char>(i);
    if (!save(store, payload, sizeof(payload), "full.bin")) return false;
    const auto info = store.latest();
    uint8_t last = 0;
    return info.size == sizeof(payload) &&
        store.readPayload(info, info.size - 1, &last, 1) && last == sizeof(payload) - 1;
}
static_assert(fullCapacity(), "The complete payload capacity must be usable");

constexpr bool legacyFormatCompatibility() {
    // Fixed v1 header for FIRST, independently encoded with the old layout.
    constexpr uint8_t header[64] = {
        0x57, 0x43, 0x56, 0x31, 0x01, 0x00, 0x00, 0x00,
        0x01, 0x00, 0x00, 0x00, 0x15, 0x00, 0x00, 0x00,
        0x37, 0x43, 0x3c, 0x3a, 0x77, 0x68, 0x65, 0x65,
        0x6c, 0x5f, 0x74, 0x65, 0x73, 0x74, 0x2e, 0x63,
        0x73, 0x76, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x79, 0x66, 0x4c, 0xd1, 0x43, 0x4d, 0x49, 0x54
    };
    FakeFlash old_flash;
    for (size_t i = 0; i < sizeof(header); ++i) old_flash.bytes[i] = header[i];
    for (size_t i = 0; i < sizeof(FIRST) - 1; ++i) old_flash.bytes[64 + i] = static_cast<uint8_t>(FIRST[i]);
    Store migrated(old_flash);
    if (!latestMatches(migrated, FIRST, sizeof(FIRST) - 1, 1) ||
        !sameName(migrated.latest(), "wheel_test.csv")) return false;
    FakeFlash new_flash;
    Store new_store(new_flash);
    if (!save(new_store, FIRST, sizeof(FIRST) - 1)) return false;
    for (size_t i = 0; i < sizeof(old_flash.bytes); ++i)
        if (old_flash.bytes[i] != new_flash.bytes[i]) return false;
    return save(migrated, SECOND, sizeof(SECOND) - 1) &&
        latestMatches(migrated, SECOND, sizeof(SECOND) - 1, 2);
}
static_assert(legacyFormatCompatibility(), "Old logs must remain readable and new CSV saves must keep the v1 byte layout");

constexpr uint8_t HELLO[] = {'h', 'e', 'l', 'l', 'o'};
static_assert(mslh::flash_file_detail::hashBytes(HELLO, sizeof(HELLO)) == 0x4f9f2cabu,
              "FNV-1a checksum must match the PC receiver's known vector");
}  // namespace
