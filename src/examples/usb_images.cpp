#include "storage_hub_app.h"
#include "filesystems/volume.h"
#include "ntfs_reader.h"
#include "ff.h"
#include "diskio_impl.h"
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

struct Sector { uint16_t index; uint8_t data[512]; };
#include "fixtures.h"

namespace {
uint32_t blocks = 8192, base = 0;
int disk = -1;
NtfsReader reader;
uint8_t buffer[16384];

// Copy-on-write sector cache for the embedded NTFS fixture. Never touches USB.
struct Change { uint32_t sector; uint8_t data[512]; };
Change* changes;
unsigned changed;
bool memorySector(bool writing, uint32_t pos, uint8_t* data) {
    unsigned i = 0;
    while (i < changed && changes[i].sector != pos) ++i;
    if (writing) {
        if (i == 512) return false;
        if (i == changed) ++changed;
        changes[i].sector = pos;
        memcpy(changes[i].data, data, 512);
    } else if (i < changed) memcpy(data, changes[i].data, 512);
    else {
        size_t lo = 0, hi = sizeof(ntfs_image) / sizeof(Sector);
        while (lo < hi) {
            size_t mid = (lo + hi) / 2;
            if (ntfs_image[mid].index < pos) lo = mid + 1;
            else hi = mid;
        }
        if (lo < sizeof(ntfs_image) / sizeof(Sector) && ntfs_image[lo].index == pos)
            memcpy(data, ntfs_image[lo].data, 512);
        else memset(data, 0, 512);
    }
    return true;
}

#define CHECK(expr) do { if (!(expr)) { Serial.printf("FAIL line %d errno %d\n", __LINE__, errno); return false; } } while (0)

bool transfer(bool writing, void* data, uint32_t first, uint32_t count) {
    if (first >= blocks || count > blocks - first) return false;
    if (changes) {
        for (uint32_t i = 0; i < count; ++i)
            if (!memorySector(writing, base + first + i, static_cast<uint8_t*>(data) + i * 512)) return false;
        return true;
    }
    const off_t offset = (base + first) * 512;
    if (lseek(disk, offset, SEEK_SET) != offset) return false;
    ssize_t bytes = count * 512;
    return (writing ? write(disk, data, bytes) : read(disk, data, bytes)) == bytes;
}

bool testVolume(bool ext);
bool syncDisk() { return changes || !fsync(disk); }
bool testNtfs() {
    auto sector = [](uint32_t pos, void* data) { return transfer(false, data, pos, 1); };
    CHECK(reader.mount(sector, blocks) == NtfsReader::Probe::Ntfs);
    uint64_t size = 0;
    CHECK(reader.open("/hello.txt", size) && size == 10);
    CHECK(reader.read(0, buffer, size) && !memcmp(buffer, "Storage OS", size));
    uint32_t start, length;
    CHECK(reader.workspace(start, length) && length == 16384 && start <= blocks - length);
    const auto full = blocks;
    base = start;
    blocks = length;
    bool ok = testVolume(false);
    base = 0;
    blocks = full;
    CHECK(ok && reader.mount(sector, blocks) == NtfsReader::Probe::Ntfs);
    CHECK(reader.workspace(start, length));
    CHECK(reader.open("/hello.txt", size) && size == 10);
    CHECK(reader.read(0, buffer, size) && !memcmp(buffer, "Storage OS", size));
    Serial.println("PASS NTFS workspace write and remount");
    return true;
}

bool fatRoundTrip(const char* drive, FATFS& fs, int variant) {
    CHECK(f_mount(&fs, drive, 1) == FR_OK && fs.fs_type == variant);
    String folder = String(drive) + "/CHECK";
    String first = folder + "/FIRST.BIN";
    String second = folder + "/NEXT.BIN";
    CHECK(f_mkdir(folder.c_str()) == FR_OK);
    FIL file{};
    CHECK(f_open(&file, first.c_str(), FA_WRITE | FA_CREATE_NEW) == FR_OK);
    for (size_t i = 0; i < sizeof(buffer); ++i) buffer[i] = uint8_t(i * 19);
    UINT count = 0;
    bool ok = f_write(&file, buffer, sizeof(buffer), &count) == FR_OK &&
              count == sizeof(buffer) && f_sync(&file) == FR_OK;
    CHECK(f_close(&file) == FR_OK && ok);
    CHECK(f_rename(first.c_str(), second.c_str()) == FR_OK);
    CHECK(f_mount(nullptr, drive, 0) == FR_OK && !fsync(disk));
    CHECK(f_mount(&fs, drive, 1) == FR_OK && fs.fs_type == variant);
    CHECK(f_open(&file, second.c_str(), FA_READ) == FR_OK);
    memset(buffer, 0, sizeof(buffer));
    ok = f_read(&file, buffer, sizeof(buffer), &count) == FR_OK && count == sizeof(buffer);
    CHECK(f_close(&file) == FR_OK && ok);
    for (size_t i = 0; i < sizeof(buffer); ++i) CHECK(buffer[i] == uint8_t(i * 19));
    CHECK(f_unlink(second.c_str()) == FR_OK && f_unlink(folder.c_str()) == FR_OK);
    return true;
}

bool testFat(int variant) {
    // Reserve the unused FatFs drive number. All its I/O stays inside the new image.
    BYTE id = FF_DRV_NOT_USED;
    CHECK(ff_diskio_get_drive(&id) == ESP_OK && id < FF_VOLUMES);
    char drive[] = {char('0' + id), ':', 0};
    static const ff_diskio_impl_t ops = {
        [](BYTE) -> DSTATUS { return 0; },
        [](BYTE) -> DSTATUS { return 0; },
        [](BYTE, BYTE* dst, DWORD pos, UINT n) {
            return transfer(false, dst, pos, n) ? RES_OK : RES_ERROR;
        },
        [](BYTE, const BYTE* src, DWORD pos, UINT n) {
            return transfer(true, const_cast<BYTE*>(src), pos, n) ? RES_OK : RES_ERROR;
        },
        [](BYTE, BYTE cmd, void* p) {
            switch (cmd) {
                case CTRL_SYNC: return fsync(disk) ? RES_ERROR : RES_OK;
                case GET_SECTOR_COUNT: *static_cast<DWORD*>(p) = blocks; break;
                case GET_SECTOR_SIZE: *static_cast<WORD*>(p) = 512; break;
                case GET_BLOCK_SIZE: *static_cast<DWORD*>(p) = 1; break;
                default: return RES_PARERR;
            }
            return RES_OK;
        }
    };
    static FATFS fs;
    ff_diskio_register(id, &ops);
    bool ok = fatRoundTrip(drive, fs, variant);
    if (f_mount(nullptr, drive, 0) != FR_OK) ok = false;
    ff_diskio_unregister(id);
    return ok;
}

bool testVolume(bool ext) {
    CHECK(volume_begin(ext, false, blocks, transfer));
    CHECK(mkdir("/img/check", 0700) != 0 && errno == EROFS);
    CHECK(volume_end());
    CHECK(volume_begin(ext, true, blocks, transfer));
    CHECK(!mkdir("/img/check", 0700));
    int fd = open("/img/check/a", O_CREAT | O_EXCL | O_WRONLY, 0600);
    CHECK(fd >= 0);
    for (size_t i = 0; i < sizeof(buffer); ++i) buffer[i] = uint8_t(i * 37);
    bool saved = write(fd, buffer, sizeof(buffer)) == sizeof(buffer) && !fsync(fd);
    CHECK(!close(fd) && saved);
    CHECK(!rename("/img/check/a", "/img/check/b"));
    CHECK(volume_end() && syncDisk());
    CHECK(volume_begin(ext, false, blocks, transfer));
    fd = open("/img/check/b", O_RDONLY);
    CHECK(fd >= 0);
    memset(buffer, 0, sizeof(buffer));
    bool loaded = read(fd, buffer, sizeof(buffer)) == sizeof(buffer);
    CHECK(!close(fd) && loaded);
    for (size_t i = 0; i < sizeof(buffer); ++i) CHECK(buffer[i] == uint8_t(i * 37));
    CHECK(volume_end());
    CHECK(volume_begin(ext, true, blocks, transfer));
    CHECK(!unlink("/img/check/b") && !rmdir("/img/check"));
    return volume_end();
}

template<size_t N>
bool exercise(const char* name, const Sector (&fixture)[N]) {
    Serial.printf("TEST %s\n", name);
    blocks = 8192;
    char path[32];
    snprintf(path, sizeof(path), "/usb/%08X.IMG", unsigned(esp_random()));
    Serial.println(path);
    struct stat st;
    CHECK(stat(path, &st) < 0 && errno == ENOENT);
    disk = open(path, O_CREAT | O_EXCL | O_RDWR, 0600);
    CHECK(disk >= 0);
    size_t next = 0;
    bool ok = true;
    for (unsigned pos = 0; pos < blocks && ok; pos += 32) {
        memset(buffer, 0, sizeof(buffer));
        while (next < N && fixture[next].index < pos + 32) {
            memcpy(buffer + (fixture[next].index - pos) * 512, fixture[next].data, 512);
            ++next;
        }
        ok = write(disk, buffer, sizeof(buffer)) == sizeof(buffer);
        if (!ok) Serial.printf("FAIL scratch write at sector %u, errno %d\n", pos, errno);
        delay(1);
    }
    if (ok && !fsync(disk)) {
        if (!strcmp(name, "FAT12")) ok = testFat(FS_FAT12);
        else if (!strcmp(name, "FAT16")) ok = testFat(FS_FAT16);
        else ok = testVolume(!strcmp(name, "ext4"));
    } else {
        if (ok) Serial.printf("FAIL sync errno %d\n", errno);
        ok = false;
    }
    if (!volume_end()) { Serial.println("FAIL unmount"); ok = false; }
    if (close(disk) || unlink(path)) { Serial.printf("FAIL cleanup errno %d\n", errno); ok = false; }
    Serial.printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

bool runTests(const String& confirmation) {
    UsbStorageLock lock;
    CHECK(lock && is_usb_mounted() && !usb_read_only());
    CHECK(get_usb_free_bytes() > 8 * 1024 * 1024);
    auto info = usb_specs();
    char expected[64];
    snprintf(expected, sizeof(expected), "TEST %04x:%04x %llu", info.vendor, info.product, info.device_bytes);
    CHECK(confirmation == expected && info.format && !strcmp(info.format, "FAT32"));
    Serial.printf("Confirmed %s %s\n", expected, info.format);
    return exercise("FAT12", fat12_image) && exercise("FAT16", fat16_image) &&
           exercise("exFAT", exfat_image) && exercise("ext4", ext4_image);
}
}

void setup() {
    Serial.begin(115200);
    if (!StorageHubApp::begin()) Serial.println("FAIL USB host");
}

void loop() {
    StorageHubApp::poll();
    if (Serial.available()) {
        String command = Serial.readStringUntil('\n');
        command.trim();
        if (command == "RAM NTFS") {
            UsbStorageLock lock;
            if (!lock || is_usb_mounted()) { Serial.println("Eject USB first."); return; }
            changed = base = 0;
            blocks = 65536;
            changes = static_cast<Change*>(ps_malloc(512 * sizeof(Change)));
            bool passed = changes && testNtfs();
            volume_end();
            free(changes);
            changes = nullptr;
            Serial.println(passed && changed ? "RAM PASS" : "RAM FAIL");
        }
        if (command.startsWith("TEST ")) Serial.println(runTests(command) ? "ALL PASS" : "TEST FAILED");
        if (command == "EJECT") Serial.println(StorageHubApp::eject() ? "EJECTED" : "FAIL eject");
    }
    delay(20);
}
