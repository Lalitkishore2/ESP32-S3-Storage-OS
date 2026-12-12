#include "usb_msc.h"
#include "ntfs_reader.h"
#include "config.h"
#include "mm_manager.h"
#include "usb/usb_host.h"
#include "usb/msc_host.h"
#include "esp_private/msc_scsi_bot.h"
#include "usb/msc_host_vfs.h"
#include "ff.h"
#include <atomic>
#include <cstring>

static SemaphoreHandle_t s_storage_lock;
static QueueHandle_t s_events;
static msc_host_device_handle_t s_device;
static msc_host_vfs_handle_t s_vfs;
static std::atomic<msc_host_device_handle_t> s_mounted_device{nullptr};
static std::atomic<uint32_t> s_generation{0};
static std::atomic<bool> s_event_overflow{false};
enum class UsbState { Uninitialized, Waiting, Mounting, Mounted, Ejected, Disconnected, NotReady, MountFailed, Fault };
static std::atomic<UsbState> s_state{UsbState::Uninitialized};
static bool s_teardown_failed;
static uint64_t s_total;
static uint64_t s_free;
static TickType_t s_capacity_tick;
static bool s_capacity_valid;
static bool s_initialized;
static NtfsReader s_reader;
static bool s_ntfs;
static StorageSpecs specs{};
static std::atomic<const char*> issue{""};
const char* usb_issue() { return issue.load(); }

// Report MBR geometry only. No volume selection or partition changes.
static void describe_layout(const uint8_t* b, uint32_t sectors) {
    if (b[510] != 0x55 || b[511] != 0xaa || !memcmp(b+3,"EXFAT   ",8) ||
        !memcmp(b+3,"NTFS    ",8) || !memcmp(b+54,"FAT",3) || !memcmp(b+82,"FAT",3)) return;
    for (unsigned i = 446; i < 510; i += 16) {
        if (b[i+4] == 0xee) {
            strcpy(specs.layout, "GPT");
            return;
        }
        uint32_t start, count;
        memcpy(&start, b+i+8, 4);
        memcpy(&count, b+i+12, 4);
        if (!count || start >= sectors || count > sectors-start) continue;
        const size_t len = strlen(specs.layout);
        snprintf(specs.layout+len, sizeof(specs.layout)-len, "%s%02X @ %lu + %lu",
                 len ? ", " : "MBR ", unsigned(b[i+4]), (unsigned long)start, (unsigned long)count);
    }
}
StorageSpecs usb_specs() { return is_usb_mounted() ? specs : StorageSpecs{}; }

// Treat USB descriptors as untrusted. Keep dashboard JSON and the UART ASCII-safe.
static void descriptor(char (&out)[49], const wchar_t (&in)[MSC_STR_DESC_SIZE]) {
    size_t n = 0;
    while (n < sizeof(out)-1 && n < MSC_STR_DESC_SIZE && in[n]) {
        const auto c = in[n];
        out[n++] = c >= 32 && c <= 126 && c != '"' && c != '\\' ? static_cast<char>(c) : '?';
    }
    out[n] = 0;
}
NtfsReader* usb_ntfs() { return s_ntfs ? &s_reader : nullptr; }

UsbStorageLock::UsbStorageLock()
    : locked_(s_storage_lock && xSemaphoreTakeRecursive(s_storage_lock, pdMS_TO_TICKS(2000)) == pdTRUE) {}

UsbStorageLock::~UsbStorageLock() {
    if (locked_) xSemaphoreGiveRecursive(s_storage_lock);
}

bool is_usb_mounted() { return s_mounted_device.load() != nullptr; }
uint32_t usb_media_generation() { return s_generation.load(); }

const char* usb_mount_state() {
    switch (s_state.load()) {
        case UsbState::Uninitialized: return "uninitialized";
        case UsbState::Waiting: return "waiting";
        case UsbState::Mounting: return "mounting";
        case UsbState::Mounted: return "mounted";
        case UsbState::Ejected: return "ejected";
        case UsbState::Disconnected: return "disconnected";
        case UsbState::NotReady: return "device_not_ready";
        case UsbState::MountFailed: return "mount_failed";
        case UsbState::Fault: return "fault";
    }
    return "fault";
}

static void msc_event_cb(const msc_host_event_t* event, void*) {
    if (event->event == msc_host_event_t::MSC_DEVICE_DISCONNECTED) {
        auto expected = event->device.handle;
        if (s_mounted_device.compare_exchange_strong(expected, nullptr)) {
            s_state.store(UsbState::Disconnected);
        }
    }
    if (xQueueSend(s_events, event, 0) != pdTRUE) s_event_overflow.store(true);
}

static bool release_device() {
    if (s_teardown_failed) return false;
    s_mounted_device.store(nullptr);
    s_capacity_valid = false;
    s_ntfs = false;
    specs = {};
    s_total = s_free = 0;
    if (s_vfs) {
        auto vfs = s_vfs;
        s_vfs = nullptr;
        esp_err_t err = msc_host_vfs_unregister(vfs);
        if (err != ESP_OK) {
            Serial.printf("[USB] Unregister failed: %s\n", esp_err_to_name(err));
            s_teardown_failed = true;
            s_state.store(UsbState::Fault);
            return false;
        }
    }
    if (s_device) {
        auto device = s_device;
        s_device = nullptr;
        // The driver can partially free the object before reporting failure.
        esp_err_t err = msc_host_uninstall_device(device);
        if (err != ESP_OK) {
            Serial.printf("[USB] Device release failed: %s\n", esp_err_to_name(err));
            s_teardown_failed = true;
            s_state.store(UsbState::Fault);
            return false;
        }
    }
    return true;
}

bool usb_eject() {
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted()) return false;
    if (!s_ntfs && mm_is_ready() && !mm_flush_all()) return false;
    if (!is_usb_mounted()) return false;
    if (!release_device()) return false;
    s_state.store(UsbState::Ejected);
    return true;
}

// Observe the pinned MSC driver's existing REQUEST SENSE without issuing
// any additional commands to the disk. Retry only a not-ready response.
static std::atomic<bool> s_not_ready{false};
extern "C" esp_err_t __real_scsi_cmd_sense(msc_host_device_handle_t, scsi_sense_data_t*);
extern "C" esp_err_t __wrap_scsi_cmd_sense(msc_host_device_handle_t dev, scsi_sense_data_t* sense) {
    *sense = {};
    const auto result = __real_scsi_cmd_sense(dev, sense);
    if (result == ESP_OK) {
        Serial.printf("[USB] SCSI sense %02X/%02X/%02X\n", sense->key, sense->code, sense->code_q);
        s_not_ready.store(sense->key == 2);
    }
    return result;
}

static void mount_device(uint8_t address) {
    if (s_device || s_teardown_failed) return;
    Serial.println("[USB] MSC device detected.");
    issue.store("");
    s_state.store(UsbState::Mounting);
    esp_err_t err;
    for (unsigned attempt = 0; ; ++attempt) {
        s_not_ready.store(false);
        err = msc_host_install_device(address, &s_device);
        if (err == ESP_OK || !s_not_ready.load() || attempt == 5 ||
            uxQueueMessagesWaiting(s_events)) break;
        Serial.println("[USB] Waiting for disk spin-up.");
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (uxQueueMessagesWaiting(s_events)) break;
    }
    if (err != ESP_OK) {
        Serial.printf("[USB] Enumeration failed: %s\n", esp_err_to_name(err));
        s_device = nullptr;
        issue.store(s_not_ready.load() ? "USB adapter detected. Check disk spin-up and enclosure power." :
                    "USB device detected but initialization failed. Check power and the data cable.");
        s_state.store(s_not_ready.load() ? UsbState::NotReady : UsbState::MountFailed);
        return;
    }
    msc_host_device_info_t info{};
    err = msc_host_get_device_info(s_device, &info);
    if (err != ESP_OK || info.sector_size != 512) {
        issue.store(err == ESP_OK ? "This drive requires a different sector size. Only 512-byte sectors are supported." :
                    "The USB adapter did not report disk geometry.");
        Serial.println("[USB] Cannot identify drive or unsupported logical sector size.");
        if (release_device()) s_state.store(UsbState::MountFailed);
        return;
    }
    Serial.printf("[USB] Last LBA %lu, sector size %lu\n", (unsigned long)info.sector_count, (unsigned long)info.sector_size);
    // usb-host-msc 1.1.4 reports READ CAPACITY(10)'s last LBA as sector_count.
    // UINT32_MAX requires READ CAPACITY(16), unavailable in this driver.
    const uint32_t sectors = info.sector_count == UINT32_MAX ? 0 : info.sector_count + 1;
    specs.device_bytes = uint64_t(sectors) * info.sector_size;
    specs.sector_bytes = info.sector_size;
    specs.vendor = info.idVendor;
    specs.product = info.idProduct;
    descriptor(specs.manufacturer, info.iManufacturer);
    descriptor(specs.model, info.iProduct);
    const auto probe = s_reader.mount([](uint32_t sector, void* data) {
        if (msc_host_read_sector(s_device, sector, data, 512) != ESP_OK) return false;
        if (!sector) describe_layout(static_cast<const uint8_t*>(data), specs.device_bytes / 512);
        return true;
    }, sectors);
    if (probe == NtfsReader::Probe::Ntfs || probe == NtfsReader::Probe::Exfat) {
        s_ntfs = true;
        s_total = s_reader.capacity();
        specs.format = probe == NtfsReader::Probe::Exfat ? "exFAT" : "NTFS";
        specs.cluster_bytes = s_reader.cluster_bytes();
        specs.start_sector = s_reader.start_sector();
    } else if (probe == NtfsReader::Probe::FatCandidate) {
        const esp_vfs_fat_mount_config_t config = {false, MAX_OPEN_FILES, 0};
        err = msc_host_vfs_register(s_device, VFS_MOUNT_PATH, &config, &s_vfs);
        if (err != ESP_OK) {
            issue.store("No compatible FAT volume mounted. Check the partition layout on a computer.");
            Serial.printf("[USB] FAT mount failed: %s\n", esp_err_to_name(err));
            if (release_device()) s_state.store(UsbState::MountFailed);
            return;
        }
    } else {
        issue.store(sectors ? "Unsupported or unreadable volume. Check the filesystem and eject cleanly on a computer." :
                    "Drive capacity exceeds this USB driver's addressing limit.");
        Serial.println("[USB] Unsupported or unreadable partition or filesystem.");
        if (release_device()) s_state.store(UsbState::MountFailed);
        return;
    }

    s_generation.fetch_add(1);
    s_state.store(UsbState::Mounted);
    s_mounted_device.store(s_device);
    Serial.println(s_ntfs ? "[USB] Volume mounted read-only." : "[USB] FAT volume mounted.");
}

static void msc_app_task(void*) {
    while (true) {
        msc_host_event_t event{};
        bool received = xQueueReceive(s_events, &event, pdMS_TO_TICKS(500)) == pdTRUE;
        if (!received && !s_event_overflow.load()) continue;
        while (true) {
            UsbStorageLock lock;
            if (!lock) continue;
            if (s_event_overflow.exchange(false)) {
                Serial.println("[USB] Event queue overflow. Reinsert drive to rescan.");
                if (release_device()) s_state.store(UsbState::MountFailed);
                xQueueReset(s_events);
                break;
            }
            if (event.event == msc_host_event_t::MSC_DEVICE_CONNECTED) {
                mount_device(event.device.address);
            } else if (event.event == msc_host_event_t::MSC_DEVICE_DISCONNECTED &&
                       s_device && event.device.handle == s_device) {
                Serial.println("[USB] Drive disconnected. Unsynchronized data may be lost.");
                if (release_device()) s_state.store(UsbState::Disconnected);
            }
            break;
        }
    }
}

static void usb_host_lib_task(void*) {
    while (true) {
        uint32_t flags = 0;
        esp_err_t err = usb_host_lib_handle_events(pdMS_TO_TICKS(500), &flags);
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT) {
            Serial.printf("[USB] Host event error: %s\n", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

bool usb_msc_init() {
    if (s_initialized) return true;
    if (s_storage_lock) return false; // A partial driver startup requires reboot.
    s_state.store(UsbState::Fault);
    s_storage_lock = xSemaphoreCreateRecursiveMutex();
    if (!s_storage_lock) return false;
    s_events = xQueueCreate(8, sizeof(msc_host_event_t));
    if (!s_events) {
        vSemaphoreDelete(s_storage_lock);
        s_storage_lock = nullptr;
        return false;
    }
    const usb_host_config_t host_config = {false, ESP_INTR_FLAG_LEVEL1};
    esp_err_t err = usb_host_install(&host_config);
    if (err != ESP_OK) {
        Serial.printf("[USB] Host install failed: %s\n", esp_err_to_name(err));
        return false;
    }
    // Register the client before handling enumeration events, including a
    // drive already connected when power is applied.
    const msc_host_driver_config_t msc_config = {true, 5, 4096, 0, msc_event_cb, nullptr};
    err = msc_host_install(&msc_config);
    if (err != ESP_OK) {
        Serial.printf("[USB] MSC install failed: %s\n", esp_err_to_name(err));
        const esp_err_t cleanup = usb_host_uninstall();
        if (cleanup != ESP_OK) Serial.printf("[USB] Host cleanup failed: %s\n", esp_err_to_name(cleanup));
        return false;
    }
    if (xTaskCreate(usb_host_lib_task, "usb_host", 4096, nullptr, 2, nullptr) != pdPASS) {
        const esp_err_t msc_cleanup = msc_host_uninstall();
        if (msc_cleanup != ESP_OK) {
            Serial.printf("[USB] MSC cleanup failed: %s\n", esp_err_to_name(msc_cleanup));
        } else {
            const esp_err_t host_cleanup = usb_host_uninstall();
            if (host_cleanup != ESP_OK) Serial.printf("[USB] Host cleanup failed: %s\n", esp_err_to_name(host_cleanup));
        }
        return false;
    }
    s_state.store(UsbState::Waiting);
    if (xTaskCreate(msc_app_task, "usb_mount", 4096, nullptr, 3, nullptr) != pdPASS) {
        s_state.store(UsbState::Fault);
        esp_err_t cleanup = msc_host_uninstall();
        if (cleanup != ESP_OK) Serial.printf("[USB] MSC cleanup failed: %s\n", esp_err_to_name(cleanup));
        return false;
    }
    s_initialized = true;
    return true;
}

static void refresh_capacity() {
    if (s_ntfs) return;
    const TickType_t now = xTaskGetTickCount();
    if (s_capacity_valid && now - s_capacity_tick < pdMS_TO_TICKS(5000)) return;
    FATFS* fs = nullptr;
    DWORD free_clusters = 0;
    // This firmware registers a single FatFS volume. The pinned MSC driver
    // allocates the first free FatFS drive number.
    if (f_getfree("0:", &free_clusters, &fs) == FR_OK && fs && fs->n_fatent >= 2) {
        const uint64_t cluster_bytes = static_cast<uint64_t>(fs->csize) * 512;
        specs.format = fs->fs_type == FS_FAT12 ? "FAT12" : fs->fs_type == FS_FAT16 ? "FAT16" :
                       fs->fs_type == FS_FAT32 ? "FAT32" : fs->fs_type == FS_EXFAT ? "exFAT" : "Unknown";
        specs.cluster_bytes = cluster_bytes;
        specs.start_sector = fs->volbase;
        s_total = (fs->n_fatent - 2) * cluster_bytes;
        s_free = free_clusters * cluster_bytes;
        s_capacity_tick = now;
        s_capacity_valid = true;
    } else {
        s_total = s_free = 0;
        s_capacity_valid = false;
    }
}

uint64_t get_usb_total_bytes() {
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted()) return 0;
    refresh_capacity();
    return is_usb_mounted() ? s_total : 0;
}

uint64_t get_usb_free_bytes() {
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted()) return 0;
    refresh_capacity();
    return is_usb_mounted() ? s_free : 0;
}

void invalidate_usb_capacity() {
    UsbStorageLock lock;
    if (lock) s_capacity_valid = false;
}
