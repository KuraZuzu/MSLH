#ifndef MSLH_FLASH_FILE_STORE_H
#define MSLH_FLASH_FILE_STORE_H

#include <cstddef>
#include <cstdint>

namespace mslh {
namespace flash_file_detail {

// Non-cryptographic corruption detection, shared with the PC receiver.
constexpr uint32_t HASH_SEED = 2166136261u;
constexpr uint32_t hashByte(uint32_t hash, uint8_t byte) {
    return (hash ^ byte) * 16777619u;
}
constexpr uint32_t hashBytes(const uint8_t* bytes, size_t size, uint32_t hash = HASH_SEED) {
    for (size_t i = 0; i < size; ++i) hash = hashByte(hash, bytes[i]);
    return hash;
}
constexpr uint32_t get32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
constexpr void put32(uint8_t* p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(value >> (i * 8));
}
}  // namespace flash_file_detail

struct FlashFileInfo {
    static constexpr size_t NAME_BYTES = 36;  // Includes the terminating NUL.
    bool valid = false;
    unsigned slot = 0;
    uint32_t sequence = 0;
    uint32_t size = 0;
    uint32_t checksum = 0;
    char name[NAME_BYTES] = {};
};

// Flash backend contract: SLOT_BYTES, read(), beginWrite(), endWrite(),
// erase(slot), programWord(offset, word). All offsets are relative to LOG start.
// Exactly two erase sectors are used. A record is published by its final word.
template<class Flash>
class FlashFileStore {
public:
    static constexpr uint32_t HEADER_BYTES = 64;
    static_assert(Flash::SLOT_BYTES >= 68 && Flash::SLOT_BYTES % 4 == 0, "Invalid flash slot size");
    static constexpr uint32_t PAYLOAD_CAPACITY = Flash::SLOT_BYTES - HEADER_BYTES;
    // Keep the v1 on-flash format compatible with the original wheel log store.
    static constexpr uint32_t MAGIC = 0x31564357u;  // WCV1 (legacy signature)
    static constexpr uint32_t COMMITTED = 0x54494D43u;  // CMIT

    constexpr explicit FlashFileStore(Flash& flash) : _flash(flash) {}

    constexpr FlashFileInfo latest() const {
        const auto first = inspect(0);
        const auto second = inspect(1);
        if (!first.valid) return second;
        if (!second.valid) return first;
        const uint32_t difference = second.sequence - first.sequence;
        return difference != 0 && difference < 0x80000000u ? second : first;
    }

    constexpr bool readPayload(const FlashFileInfo& info, uint32_t offset, uint8_t* data, size_t size) const {
        return info.valid && info.slot < 2 && offset <= info.size && size <= info.size - offset &&
            (data != nullptr || size == 0) &&
            _flash.read(info.slot * Flash::SLOT_BYTES + HEADER_BYTES + offset, data, size);
    }

    class Writer {
    public:
        constexpr Writer(Flash& flash, unsigned slot) : _flash(flash), _offset(slot * Flash::SLOT_BYTES + HEADER_BYTES) {}

        constexpr bool append(const char* bytes, size_t size) {
            if (!_ok || (bytes == nullptr && size != 0) || size > PAYLOAD_CAPACITY - _size) return _ok = false;
            for (size_t i = 0; i < size; ++i) {
                const auto byte = static_cast<uint8_t>(bytes[i]);
                _word = (_word & ~(0xffu << (_used * 8))) | (uint32_t(byte) << (_used * 8));
                ++_used;
                ++_size;
                _hash = flash_file_detail::hashByte(_hash, byte);
                if (_used == 4 && !flush()) return false;
            }
            return true;
        }

        constexpr bool finish() { return _ok && (_used == 0 || flush()); }
        constexpr uint32_t size() const { return _size; }
        constexpr uint32_t checksum() const { return _hash; }

    private:
        constexpr bool flush() {
            if (!_flash.programWord(_offset, _word)) return _ok = false;
            _offset += 4;
            _word = 0xffffffffu;
            _used = 0;
            return true;
        }
        Flash& _flash;
        uint32_t _offset;
        uint32_t _size = 0;
        uint32_t _hash = flash_file_detail::HASH_SEED;
        uint32_t _word = 0xffffffffu;
        unsigned _used = 0;
        bool _ok = true;
    };

    template<class Producer>
    constexpr bool save(const char* name, Producer produce) {
        // Validate/copy before touching flash, including names from an old record.
        char saved_name[FlashFileInfo::NAME_BYTES] = {};
        if (name == nullptr || name[0] == '\0') return false;
        size_t length = 0;
        while (length < sizeof(saved_name) && name[length] != '\0') {
            saved_name[length] = name[length];
            ++length;
        }
        if (length == sizeof(saved_name)) return false;
        const auto previous = latest();
        const unsigned slot = previous.valid ? 1u - previous.slot : 0u;
        if (!_flash.beginWrite()) return false;
        const bool ok = saveUnlocked(saved_name, produce, previous, slot);
        _flash.endWrite();
        return ok;
    }

private:
    template<class Producer>
    constexpr bool saveUnlocked(const char* name, Producer produce, const FlashFileInfo& previous, unsigned slot) {
        using namespace flash_file_detail;
        if (!_flash.erase(slot)) return false;
        Writer writer(_flash, slot);
        if (!produce(writer) || !writer.finish() || writer.size() == 0) return false;
        uint32_t readback = 0;
        if (!payloadHash(slot, writer.size(), readback) || readback != writer.checksum()) return false;

        uint8_t header[HEADER_BYTES] = {};
        put32(header, MAGIC);
        put32(header + 4, 1);  // format version
        put32(header + 8, previous.valid ? previous.sequence + 1u : 1u);
        put32(header + 12, writer.size());
        put32(header + 16, writer.checksum());
        for (size_t i = 0; name[i] != '\0'; ++i) header[20 + i] = static_cast<uint8_t>(name[i]);
        put32(header + 56, hashBytes(header, 56));
        put32(header + 60, COMMITTED);
        const uint32_t base = slot * Flash::SLOT_BYTES;
        for (unsigned offset = 0; offset < 60; offset += 4)
            if (!_flash.programWord(base + offset, get32(header + offset))) return false;
        // This word is programmed only after all payload and metadata writes.
        if (!_flash.programWord(base + 60, COMMITTED)) return false;
        return inspect(slot).valid;
    }

public:
    constexpr FlashFileInfo inspect(unsigned slot) const {
        using namespace flash_file_detail;
        FlashFileInfo info;
        if (slot >= 2) return info;
        uint8_t header[HEADER_BYTES] = {};
        if (!_flash.read(slot * Flash::SLOT_BYTES, header, sizeof(header)) ||
            get32(header) != MAGIC || get32(header + 4) != 1 ||
            get32(header + 60) != COMMITTED || get32(header + 56) != hashBytes(header, 56)) return info;
        const uint32_t size = get32(header + 12);
        if (size == 0 || size > PAYLOAD_CAPACITY) return info;
        size_t name_length = 0;
        while (name_length < FlashFileInfo::NAME_BYTES && header[20 + name_length] != 0) ++name_length;
        if (name_length == 0 || name_length == FlashFileInfo::NAME_BYTES) return info;
        uint32_t checksum = 0;
        if (!payloadHash(slot, size, checksum) || checksum != get32(header + 16)) return info;
        info.valid = true;
        info.slot = slot;
        info.sequence = get32(header + 8);
        info.size = size;
        info.checksum = checksum;
        for (size_t i = 0; i < name_length; ++i) info.name[i] = static_cast<char>(header[20 + i]);
        return info;
    }

private:
    constexpr bool payloadHash(unsigned slot, uint32_t size, uint32_t& checksum) const {
        using namespace flash_file_detail;
        uint8_t buffer[64] = {};
        checksum = HASH_SEED;
        for (uint32_t offset = 0; offset < size;) {
            const uint32_t count = size - offset < sizeof(buffer) ? size - offset : sizeof(buffer);
            if (!_flash.read(slot * Flash::SLOT_BYTES + HEADER_BYTES + offset, buffer, count)) return false;
            checksum = hashBytes(buffer, count, checksum);
            offset += count;
        }
        return true;
    }
    Flash& _flash;
};

}  // namespace mslh

#endif
