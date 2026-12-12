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
constexpr uint32_t blocks = 8192;
int disk = -1;
NtfsReader reader;
uint8_t buffer[16384];

#define CHECK(expr) do { if (!(expr)) { Serial.printf("FAIL line %d errno %d\n", __LINE__, errno); return false; } } while (0)

bool transfer(bool writing, void* data, uint32_t first, uint32_t count) {
    if (first >= blocks || count > blocks - first) return false;
    const off_t offset = first * 512;
    if (lseek(disk, offset, SEEK_SET) != offset) return false;
    ssize_t bytes = count * 512;
    return (writing ? write(disk, data, bytes) : read(disk, data, bytes)) == bytes;
}

bool testNtfs() {
    auto sector = [](uint32_t pos, void* data) { return transfer(false, data, pos, 1); };
    CHECK(reader.mount(sector, blocks) == NtfsReader::Probe::Ntfs);
    uint64_t size = 0;
    CHECK(reader.open("/hello.txt", size) && size == 10);
    CHECK(reader.read(0, buffer, size) && !memcmp(buffer, "Storage OS", size));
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
    CHECK(volume_end() && !fsync(disk));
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
        delay(1);
    }
    if (ok && !fsync(disk)) {
        if (!strcmp(name, "NTFS")) ok = testNtfs();
        else if (!strcmp(name, "FAT12")) ok = testFat(FS_FAT12);
        else if (!strcmp(name, "FAT16")) ok = testFat(FS_FAT16);
        else ok = testVolume(!strcmp(name, "ext4"));
    } else ok = false;
    if (!volume_end()) ok = false;
    if (close(disk) || unlink(path)) ok = false;
    Serial.printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

bool runTests(const String& confirmation) {
    UsbStorageLock lock;
    CHECK(lock && is_usb_mounted() && !usb_read_only());
    CHECK(get_usb_free_bytes() > 8388608);
    auto info = usb_specs();
    char expected[64];
    snprintf(expected, sizeof(expected), "TEST %04x:%04x %llu", info.vendor, info.product, info.device_bytes);
    CHECK(confirmation == expected && info.format && !strcmp(info.format, "FAT32"));
    Serial.printf("Confirmed %s %s\n", expected, info.format);
    return exercise("FAT12", fat12_image) && exercise("FAT16", fat16_image) &&
           exercise("exFAT", exfat_image) && exercise("ext4", ext4_image) && exercise("NTFS", ntfs_image);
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
        if (command.startsWith("TEST ")) Serial.println(runTests(command) ? "ALL PASS" : "TEST FAILED");
        if (command == "EJECT") Serial.println(StorageHubApp::eject() ? "EJECTED" : "FAIL eject");
    }
    delay(20);
}
