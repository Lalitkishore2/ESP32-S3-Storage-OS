#include "mm_io.h"
#include <Arduino.h>
#include "usb_msc.h"
#include "esp_rom_crc.h"
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr uint32_t page_magic = 0x31475053; // "SPG1", little endian
struct PageHeader {
    uint32_t magic;
    uint32_t id;
    uint32_t generation;
    uint32_t length;
    uint32_t data_crc;
    uint32_t header_crc;
};
static_assert(sizeof(PageHeader) == 24, "Unexpected on-disk header layout");

enum class Record { Missing, Corrupt, Unreadable, Valid };

void page_path(mm_page_id_t id, char (&path)[96], const char* extension) {
    snprintf(path, sizeof(path), "%s/pg_%08X.%s", MM_CACHE_DIR,
             static_cast<unsigned>(id), extension);
}

uint32_t header_crc(const PageHeader& header) {
    return esp_rom_crc32_le(0, reinterpret_cast<const uint8_t*>(&header),
                            offsetof(PageHeader, header_crc));
}

Record read_record(mm_page_id_t id, const char* extension, uint8_t* output, uint32_t& generation) {
    if (!is_usb_mounted()) return Record::Unreadable;
    char path[96];
    page_path(id, path, extension);
    FILE* file = fopen(path, "rb");
    if (!file) return errno == ENOENT ? Record::Missing : Record::Unreadable;
    PageHeader header{};
    Record state = Record::Corrupt;
    if (fread(&header, 1, sizeof(header), file) == sizeof(header) &&
        header.magic == page_magic && header.id == id && header.length == MM_PAGE_SIZE &&
        header.header_crc == header_crc(header)) {
        uint8_t scratch[512]{};
        static_assert(MM_PAGE_SIZE % sizeof(scratch) == 0, "Page must contain whole read chunks");
        uint32_t crc = 0;
        size_t offset = 0;
        for (; offset < MM_PAGE_SIZE; offset += sizeof(scratch)) {
            uint8_t* target = output ? output + offset : scratch;
            if (fread(target, 1, sizeof(scratch), file) != sizeof(scratch)) break;
            crc = esp_rom_crc32_le(crc, target, sizeof(scratch));
        }
        if (offset == MM_PAGE_SIZE && crc == header.data_crc && fgetc(file) == EOF) {
            state = Record::Valid;
            generation = header.generation;
        }
    }
    const bool io_error = ferror(file) != 0;
    if (fclose(file) != 0 || io_error || !is_usb_mounted()) return Record::Unreadable;
    return state;
}

bool read_legacy(mm_page_id_t id, uint8_t* buffer) {
    char path[96];
    page_path(id, path, "bin");
    FILE* file = fopen(path, "rb");
    if (!file) return false;
    const bool complete = fread(buffer, 1, MM_PAGE_SIZE, file) == MM_PAGE_SIZE &&
                          fgetc(file) == EOF && !ferror(file);
    return fclose(file) == 0 && complete && is_usb_mounted();
}
}

bool mm_io_read_page(mm_page_id_t id, uint8_t* buffer) {
    if (!is_usb_mounted() || !buffer || id == MM_INVALID_PAGE_ID) return false;
    uint32_t first = 0, second = 0;
    const auto a = read_record(id, "pa", buffer, first);
    const auto b = read_record(id, "pb", nullptr, second);
    if (a == Record::Unreadable || b == Record::Unreadable) return false;
    if (b == Record::Valid && (a != Record::Valid || second > first)) {
        return read_record(id, "pb", buffer, second) == Record::Valid;
    }
    if (a == Record::Valid) return true;
    if (a == Record::Missing && b == Record::Missing) return read_legacy(id, buffer);
    return false;
}

bool mm_io_write_page(mm_page_id_t id, const uint8_t* buffer) {
    if (!is_usb_mounted() || !buffer || id == MM_INVALID_PAGE_ID) return false;
    if (mkdir(MM_CACHE_DIR, 0700) != 0 && errno != EEXIST) return false;
    uint32_t first = 0, second = 0;
    const auto a = read_record(id, "pa", nullptr, first);
    const auto b = read_record(id, "pb", nullptr, second);
    if (a == Record::Unreadable || b == Record::Unreadable) return false;
    const bool keep_first = a == Record::Valid && (b != Record::Valid || first >= second);
    const uint32_t generation = keep_first ? first : second;
    if (generation == UINT32_MAX || !is_usb_mounted()) return false;
    char path[96];
    page_path(id, path, keep_first ? "pb" : "pa");
    FILE* file = fopen(path, "wb");
    if (!file) return false;

    PageHeader header{page_magic, id, generation + 1, MM_PAGE_SIZE,
                      esp_rom_crc32_le(0, buffer, MM_PAGE_SIZE), 0};
    header.header_crc = header_crc(header);
    const bool complete = fwrite(&header, 1, sizeof(header), file) == sizeof(header) &&
                          fwrite(buffer, 1, MM_PAGE_SIZE, file) == MM_PAGE_SIZE &&
                          fflush(file) == 0 && fsync(fileno(file)) == 0;
    const bool closed = fclose(file) == 0;
    // A checked failure must not leave a newer, readable record selected.
    if ((!complete || !closed) && is_usb_mounted()) {
        if (unlink(path) != 0) Serial.println("[MM] Failed to discard incomplete page record.");
    }
    invalidate_usb_capacity();
    return complete && closed && is_usb_mounted();
}

uint32_t mm_io_flush_dirty(PageTable* table, uint8_t* cache) {
    uint32_t flushed = 0;
    for (int i = 0; i < MM_CACHE_PAGES && is_usb_mounted(); ++i) {
        auto* entry = table->entry_at(i);
        if (entry->valid && entry->dirty &&
            mm_io_write_page(entry->page_id, cache + entry->psram_offset)) {
            table->mark_clean(entry->page_id);
            ++flushed;
        }
    }
    return flushed;
}
