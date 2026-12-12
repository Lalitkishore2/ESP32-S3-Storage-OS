#include "usb_startup.h"
#include "ntfs_reader.h"
#include "mm_io.h"
#include "mm_manager.h"
#include "usb_msc.h"
#include "storage_service.h"
#include <array>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

TestSerial Serial;
TickType_t test_ticks;
static bool mounted = true;
static uint32_t generation = 1;
static bool fail_sync;
static NtfsReader* reader;
NtfsReader* usb_ntfs() { return reader; }
bool usb_read_only() { return reader != nullptr; }
bool is_usb_mounted() { return mounted; }
uint32_t usb_media_generation() { return generation; }
UsbStorageLock::UsbStorageLock() : locked_(true) {}
UsbStorageLock::~UsbStorageLock() {}
void invalidate_usb_capacity() {}
extern "C" int __real_fsync(int);
extern "C" int __wrap_fsync(int fd) {
    if (!fail_sync) return __real_fsync(fd);
    errno = EIO;
    return -1;
}

using Page = std::array<uint8_t, MM_PAGE_SIZE>;

static void test_paths() {
    char path[64];
    assert(sanitize_usb_path("//folder//photo..jpg/", path, sizeof(path)));
    assert(!strcmp(path, VFS_MOUNT_PATH "/folder/photo..jpg"));
    assert(sanitize_usb_path("/", path, sizeof(path)));
    assert(!strcmp(path, VFS_MOUNT_PATH));
    for (const char* invalid : {"/../other", "/../", "./file", "/a/.. /b",
                               "/a\\..\\b", "0:/b", "/a/name.", "/a/b\r\n"} ) {
        assert(!sanitize_usb_path(invalid, path, sizeof(path)));
    }
    assert(!sanitize_usb_path("too-long", path, 5));
    assert(!sanitize_usb_path(nullptr, path, sizeof(path)));
}

static void test_page_table() {
    PageTable table;
    table.init();
    assert(!table.insert(MM_INVALID_PAGE_ID, MM_TIER_PSRAM));
    auto* a = table.insert(1023, MM_TIER_PSRAM);
    auto* b = table.insert(2047, MM_TIER_PSRAM);
    auto* c = table.insert(3071, MM_TIER_PSRAM);
    assert(a && b && c && table.insert(2047, MM_TIER_PSRAM) == b);
    assert(table.used_count() == 3);
    assert(table.mark_dirty(2047) && table.mark_dirty(2047));
    assert(table.dirty_count() == 1);
    assert(table.remove(1023));
    assert(table.lookup(2047) == b && table.lookup(3071) == c);
    assert(table.set_pinned(3071, true));
    assert(table.evict_candidate() == 2047);
    assert(table.remove(2047) && table.dirty_count() == 0);
    assert(table.evict_candidate() == MM_INVALID_PAGE_ID);
    assert(table.lookup(3071) == c);
}

static void test_disk_records() {
    assert(mkdir(VFS_MOUNT_PATH, 0700) == 0);
    Page a{}, b{}, out{};
    for (size_t i = 0; i < a.size(); ++i) {
        a[i] = i & 255;
        b[i] = (i + 9) & 255;
    }

    assert(!mm_io_read_page(1, out.data()));
    assert(mm_io_write_page(1, a.data()));
    assert(mm_io_write_page(1, b.data()));
    assert(mm_io_read_page(1, out.data()) && out == b);
    fail_sync = true;
    assert(!mm_io_write_page(1, a.data()));
    fail_sync = false;
    assert(mm_io_read_page(1, out.data()) && out == b);
    assert(mm_io_write_page(1, a.data()));
    assert(mm_io_write_page(1, b.data()));

    // Interrupted newer record, then a checksum mismatch in the repaired record.
    assert(truncate(MM_CACHE_DIR "/pg_00000001.pb", 36) == 0);
    assert(mm_io_read_page(1, out.data()) && out == a);
    assert(mm_io_write_page(1, b.data()));
    FILE* record = fopen(MM_CACHE_DIR "/pg_00000001.pb", "r+b");
    assert(record && fseek(record, 50, SEEK_SET) == 0);
    assert(fputc(255, record) == 255 && fclose(record) == 0);
    assert(mm_io_read_page(1, out.data()) && out == a);
    assert(truncate(MM_CACHE_DIR "/pg_00000001.pa", 10) == 0);
    assert(!mm_io_read_page(1, out.data()));

    FILE* legacy = fopen(MM_CACHE_DIR "/pg_00000002.bin", "wb");
    assert(legacy && fwrite(b.data(), 1, b.size(), legacy) == b.size() && fclose(legacy) == 0);
    assert(mm_io_read_page(2, out.data()) && out == b);
    assert(mm_io_write_page(2, a.data()));
    assert(mm_io_read_page(2, out.data()) && out == a);
}

static void test_cache_failure() {
    assert(mm_init());
    Page page{}, output{};
    page.fill(0xA5);
    assert(mm_read(93, output.data(), output.size()) == 0);
    assert(mm_get_stats().used_pages == 0);
    assert(mm_write(93, page.data(), page.size()) == page.size());
    assert(mm_get_stats().dirty_pages == 1);
    fail_sync = true;
    assert(!mm_flush(93));
    assert(!mm_flush_all());
    assert(mm_get_stats().dirty_pages == 1);
    assert(mm_read(93, output.data(), output.size()) == output.size() && output == page);
    fail_sync = false;
    assert(mm_flush(93) && mm_get_stats().dirty_pages == 0);

    assert(mm_write(94, page.data(), page.size()) == page.size());
    mounted = false;
    assert(mm_read(94, output.data(), output.size()) == 0);
    assert(!mm_flush_all());
    assert(mm_get_stats().dirty_pages == 0);
    ++generation;
    mounted = true;
    assert(mm_read(94, output.data(), output.size()) == 0);
    assert(mm_get_stats().used_pages == 0);

    for (mm_page_id_t id = 1000; id < 1000 + MM_CACHE_PAGES; ++id) {
        assert(mm_write(id, page.data(), page.size()) == page.size());
    }
    fail_sync = true;
    assert(mm_write(1000 + MM_CACHE_PAGES, page.data(), page.size()) == 0);
    assert(mm_get_stats().used_pages == MM_CACHE_PAGES && mm_get_stats().dirty_pages == MM_CACHE_PAGES);
    assert(mm_read(1000, output.data(), output.size()) == output.size() && output == page);
    fail_sync = false;

    void* aligned = mm_alloc(96, {MM_TIER_SRAM, false, 64});
    assert(aligned && reinterpret_cast<uintptr_t>(aligned) % 64 == 0);
    mm_free(aligned);
    assert(!mm_alloc(64, {MM_TIER_SRAM, false, 7}));
    assert(!mm_alloc(64, {MM_TIER_USB, false, 0}));
}

static void test_file_service() {
    const uint8_t payload[] = {0, 1, 255, 2, 0};
    {
        StagedStorageFile file;
        assert(file.open("/STGHUB/internal") == StorageStatus::InvalidPath);
        assert(file.open("/data.bin") == StorageStatus::Ok);
        assert(file.write(payload, sizeof(payload)).bytes == sizeof(payload));
        fail_sync = true;
        assert(file.commit() == StorageStatus::IoError);
        assert(access(VFS_MOUNT_PATH "/data.bin", F_OK) != 0);
        fail_sync = false;
    }
    {
        StagedStorageFile file;
        assert(file.open("/data.bin") == StorageStatus::Ok);
        assert(file.write(payload, sizeof(payload)).status == StorageStatus::Ok);
        assert(file.commit() == StorageStatus::Ok);
    }
    StagedStorageFile duplicate;
    assert(duplicate.open("/data.bin") == StorageStatus::Exists);
    StorageReader file;
    assert(file.open("/data.bin") == StorageStatus::Ok && file.size() == sizeof(payload));
    assert(file.seek(2) == StorageStatus::Ok);
    uint8_t output[3]{};
    const auto result = file.read(output, sizeof(output));
    assert(result.status == StorageStatus::Ok && result.bytes == sizeof(output));
    assert(memcmp(output, payload + 2, sizeof(output)) == 0);
    assert(file.close() == StorageStatus::Ok);
}

static void test_usb_startup() {
    using namespace UsbStartup;
    assert(protectedId(0x152d0578) && protectedId(0x0bc2ab24) && !protectedId(0x090c1000));
    uint8_t packet[31];
    uint8_t inquiry[21]={'U','S','B','C', 1,0,0,0, 36,0,0,0, 128,0,12, 0x12,0,0,0,36,0};
    assert(prepareCommand(packet,inquiry) && packet[14]==6 && packet[19]==36);
    for (unsigned i=21;i<31;i++) assert(packet[i]==0);
    uint8_t read[25]={'U','S','B','C', 2,0,0,0, 0,2,0,0, 128,0,12, 0x28,0,0,0,0,1,0,0,1,0};
    assert(prepareCommand(packet,read) && packet[14]==10 && packet[23]==1);
    packet[15]=0x2a;
    packet[12]=0;
    assert(writeWithin(packet,1,1));
    assert(!writeWithin(packet,2,100));
    packet[19]=8; packet[20]=0;
    assert(!writeWithin(packet,2080,100));
    packet[20]=32;
    assert(writeWithin(packet,2080,100));
    packet[23]=2;
    assert(!writeWithin(packet,2080,100));
    packet[9]=4;
    assert(!writeWithin(packet,2080,1));
    assert(writeWithin(packet,2080,2));
    memset(packet+17,0xff,4);
    assert(!writeWithin(packet,UINT32_MAX,2));
    for (unsigned i=25;i<31;i++) assert(packet[i]==0);
    read[15]=0xff;
    assert(!prepareCommand(packet,read));
    assert(retry(1, 3000, noSense, true));
    assert(!retry(1, 3000, noSense, false));
    assert(retry(2, 10000, 0x020401, false)); // becoming ready
    assert(retry(2, 10000, 0x062900, false)); // unit attention
    assert(!retry(1, 1000, 0x023a00, true)); // no medium
    assert(!retry(1, 1000, 0x020403, true)); // intervention required
    assert(!retry(1, 1000, 0x031100, true)); // medium error
    assert(!retry(1, 1000, 0x044400, true)); // hardware error
    assert(!retry(1, 1000, 0x052000, true)); // illegal command
    assert(!retry(limit, 10000, 0x020401, true));
    assert(!retry(2, budget, 0x020401, true));
    assert(backoff(1)==1000 && backoff(2)==2000 && backoff(6)==3000);
}

int main() {
    test_usb_startup();
    test_paths();
    test_page_table();
    test_disk_records();
    test_cache_failure();
    test_file_service();
    NtfsReader ntfs{};
    reader = &ntfs;
    StagedStorageFile upload;
    assert(upload.open("/blocked.bin") == StorageStatus::ReadOnly);
    assert(access(VFS_MOUNT_PATH "/blocked.bin", F_OK) != 0);
    reader = nullptr;
    puts("PASS: path validation, page table, disk records, failed sync, media generation, staged binary files");
}
