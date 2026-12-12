#include "usb_msc.h"
#include "usb_startup.h"
#include "filesystems/volume.h"
#include "filesystems/nt_volume.h"
#include "ntfs_reader.h"
#include "config.h"
#include "mm_manager.h"
#include "usb/usb_host.h"
#include "usb/msc_host.h"
#include "esp_private/msc_scsi_bot.h"
#include "../private_include/msc_common.h"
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


// All partition offsets are in 512-byte sectors. Never expose a write path
// to an unknown partition, or let an alternate VFS address neighbouring data.
static uint32_t linux_start, linux_count, volume_start, volume_count;
static uint32_t fat_info_sector;
static bool special, ext, can_write, rw;
static uint32_t word(const uint8_t* p) {
    uint32_t v;
    memcpy(&v,p,sizeof(v));
    return v;
}
static bool transfer(bool write, void* data, uint32_t at, uint32_t n) {
    if (!s_device || at>=volume_count || n>volume_count-at) return false;
    auto* p=static_cast<uint8_t*>(data);
    while (n--) {
        const auto lba=volume_start+at++;
        if ((write ? scsi_cmd_write10(s_device,p,lba,1,512) :
                     scsi_cmd_read10(s_device,p,lba,1,512)) != ESP_OK) return false;
        p+=512;
    }
    return true;
}
bool usb_read_only() { return (s_ntfs || special) && !rw; }

bool usb_open_workspace() {
    UsbStorageLock lock;
    if (!lock || !is_usb_mounted() || !s_ntfs || rw || !specs.format || strcmp(specs.format, "NTFS") ||
        UsbStartup::protectedId((uint32_t(specs.vendor) << 16) | specs.product)) return false;
    uint32_t first, count;
    if (!s_reader.workspace(first, count) || !is_usb_mounted() ||
        uint64_t(first) + count > specs.device_bytes / 512) return false;
    volume_start = first;
    volume_count = count;
    if (!volume_begin(false, false, count, transfer)) {
        volume_count = volume_start = 0;
        return false;
    }
    s_ntfs = ext = rw = s_capacity_valid = false;
    special = specs.write_capable = can_write = true;
    s_total = s_free = 0;
    specs.format = "NTFS workspace (exFAT)";
    specs.cluster_bytes = 4096;
    specs.start_sector = first;
    s_generation.fetch_add(1);
    return true;
}

bool usb_set_write(bool on) {
    if (s_ntfs) {
        if (rw==on) return true;
        if (!is_usb_mounted() || !specs.write_capable) return false;
        if (on) {
            volume_start=s_reader.start_sector();
            volume_count=s_reader.capacity()/512;
            if (!nt_volume_begin(volume_count,transfer)) {
                volume_count=volume_start=0;
                issue.store("NTFS write mount refused. Check the volume in Windows and eject it safely.");
                return false;
            }
            issue.store("");
            rw=true;
            return true;
        }
        if (mm_is_ready() && !mm_flush_all()) return false;
        rw=false;
        const bool closed=nt_volume_end();
        volume_count=volume_start=0;
        // Refresh the MFT run list after the writer has grown the volume's metadata.
        if (!closed || !is_usb_mounted() || s_reader.mount([](uint32_t sector,void* data) {
            return scsi_cmd_read10(s_device,static_cast<uint8_t*>(data),sector,1,512)==ESP_OK;
        },specs.device_bytes/512)!=NtfsReader::Probe::Ntfs) {
            issue.store("Could not close NTFS cleanly. Check drive before reuse.");
            s_mounted_device.store(nullptr);
            s_state.store(UsbState::Fault);
            return false;
        }
        return true;
    }
    if (!special) return !on || !s_ntfs;
    if (rw==on) return true;
    if (on && !can_write) return false;
    if (!on && mm_is_ready() && !mm_flush_all()) return false;
    if (!volume_end() || !volume_begin(ext,on,volume_count,transfer)) {
        rw=false;
        s_mounted_device.store(nullptr);
        s_state.store(UsbState::Fault);
        issue.store("Could not change access mode. Disconnect and check this volume.");
        s_teardown_failed=true;
        return false;
    }
    rw=on;
    s_capacity_valid=false;
    return true;
}

// Local serial inspection only. No raw sector API over unencrypted Wi-Fi.
void usb_inspect_sector(const char* offset) {
    UsbStorageLock lock;
    char* end=nullptr;
    const auto n=strtoull(offset,&end,10);
    uint8_t buf[512];
    if (!lock || !is_usb_mounted() || !linux_count || !*offset || *end ||
        n>=linux_count || scsi_cmd_read10(s_device,buf,linux_start+n,1,512)!=ESP_OK) {
        Serial.println("[USB] No such Linux partition sector.");
        return;
    }
    // One UART write so an integrated project's output cannot split the hex.
    static const char digits[]="0123456789abcdef";
    char line[1060];
    size_t used=snprintf(line,sizeof(line),"[USB] LBA %lu ",(unsigned long)(linux_start+n));
    for (auto byte:buf) {
        line[used++]=digits[byte>>4];
        line[used++]=digits[byte&15];
    }
    line[used++]='\n';
    Serial.write(reinterpret_cast<const uint8_t*>(line),used);
}

static bool inspect_ext(uint32_t sectors) {
    const uint32_t start=linux_count ? linux_start : 0;
    const uint32_t count=linux_count ? linux_count : sectors;
    if (count<4 || (!linux_count && specs.layout[0])) return false;
    uint8_t sb[1024];
    if (scsi_cmd_read10(s_device,sb,start+2,1,512)!=ESP_OK ||
        sb[56]!=0x53 || sb[57]!=0xef ||
        scsi_cmd_read10(s_device,sb+512,start+3,1,512)!=ESP_OK) return false;
    const auto compat=word(sb+92), incompat=word(sb+96), ro=word(sb+100);
    const auto shift=word(sb+24);
    const auto blocks=word(sb+4);
    const auto inode=unsigned(sb[88])+(unsigned(sb[89])<<8);
    if (shift>2 || !blocks || word(sb+336) || blocks>(count>>(shift+1)) ||
        sb[58]!=1 || sb[59] || sb[90] || sb[91] || word(sb+232) ||
        !(incompat & 0x40) || (incompat & ~0x2c2u) || (ro & ~0x47bu) ||
        !word(sb+32) || !word(sb+40) || word(sb+32)>(8192u<<shift) ||
        word(sb+40)>(8192u<<shift) || (inode!=128 && inode!=256) ||
        ((incompat&0x80) && (sb[254]!=64 || sb[255]))) return false;
    if (ro&0x400) {
        uint32_t crc=~0u;
        for (unsigned i=0;i<1020;i++) {
            crc^=sb[i];
            for (unsigned j=0;j<8;j++) crc=(crc>>1)^((crc&1)?0x82f63b78u:0u);
        }
        if (crc!=word(sb+1020)) return false;
    }
    volume_start=start;
    volume_count=blocks<<(shift+1);
    can_write=!(compat & ~0x38u) && (ro&0x400) && (incompat&2);
    specs.start_sector=start;
    specs.cluster_bytes=1024u<<shift;
    specs.format="ext4";
    ext=true;
    return true;
}

static void describe_layout(const uint8_t* b, uint32_t sectors) {
    if (b[510] != 0x55 || b[511] != 0xaa || !memcmp(b+3,"EXFAT   ",8) ||
        !memcmp(b+3,"NTFS    ",8) || !memcmp(b+54,"FAT",3) || !memcmp(b+82,"FAT",3)) return;
    for (unsigned i = 446; i < 510; i += 16) {
        if (b[i+4] == 0xee) {
            linux_count=linux_start=0;
            strcpy(specs.layout, "GPT");
            return;
        }
        uint32_t start, count;
        memcpy(&start, b+i+8, 4);
        memcpy(&count, b+i+12, 4);
        if (!count || start >= sectors || count > sectors-start) continue;
        if (b[i+4]==0x83 && start && !linux_count) {
            linux_start=start;
            linux_count=count;
        }
        const size_t len = strlen(specs.layout);
        snprintf(specs.layout+len, sizeof(specs.layout)-len, "%s%02X @ %lu + %lu",
                 len ? ", " : "MBR ", unsigned(b[i+4]), (unsigned long)start, (unsigned long)count);
    }
}
static void refresh_capacity();
StorageSpecs usb_specs() {
    // FatFs identifies the variant and cluster geometry on its first capacity query.
    if (is_usb_mounted() && !specs.format) refresh_capacity();
    return is_usb_mounted() ? specs : StorageSpecs{};
}

// Treat USB descriptors as untrusted. Keep dashboard JSON and the UART ASCII-safe.
static void descriptor(char (&out)[49], const wchar_t (&in)[MSC_STR_DESC_SIZE]) {
    size_t n = 0;
    while (n < sizeof(out)-1 && n < MSC_STR_DESC_SIZE && in[n]) {
        const auto c = in[n];
        out[n++] = c >= 32 && c <= 126 && c != '"' && c != '\\' ? static_cast<char>(c) : '?';
    }
    out[n] = 0;
}
NtfsReader* usb_ntfs() { return s_ntfs && !rw ? &s_reader : nullptr; }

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
    if ((s_ntfs && rw && !nt_volume_end()) || (special && !volume_end())) {
        s_teardown_failed=true;
        s_state.store(UsbState::Fault);
        return false;
    }
    special=rw=can_write=ext=false;
    linux_count=linux_start=volume_start=volume_count=0;
    fat_info_sector=0;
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
    if (!usb_read_only() && mm_is_ready() && !mm_flush_all()) return false;
    if (!is_usb_mounted()) return false;
    if (!release_device()) return false;
    s_state.store(UsbState::Ejected);
    return true;
}

// Observe the pinned MSC driver's existing commands. All fields visible
// to /api/stats are atomic because startup owns the storage lock.
namespace {
using namespace UsbStartup;
std::atomic<unsigned> attempt{0};
std::atomic<uint32_t> senseCode{noSense}, bridge{0}, started{0}, duration{0};
std::atomic<int> lastError{0};
std::atomic<const char*> stage{"Idle"};

bool interrupted() {
    return s_event_overflow.load() || uxQueueMessagesWaiting(s_events);
}
bool wait_connected(unsigned ms) {
    for (unsigned i=0; i<ms; i+=100) {
        if (interrupted()) return false;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    return !interrupted();
}
const char* startup_failure(esp_err_t err, uint32_t sense) {
    if (sense != noSense) {
        if ((sense >> 8) == 0x023a) return "The enclosure reports no medium. Check the SATA connection and disk power.";
        if ((sense >> 16) == 2) return "The disk is not ready. Check spin-up and enclosure power.";
        if ((sense >> 16) == 3) return "The disk reported a medium error. Check it on a computer.";
        if ((sense >> 16) == 4) return "The device reported a hardware error. Check the drive and enclosure.";
        if ((sense >> 16) == 5) return "The enclosure rejected a storage command. Check USB bulk-only compatibility.";
    }
    if (err == ESP_ERR_INVALID_STATE) return "USB connection lost or controller unavailable. Stop if the disk clicks or beeps.";
    if (err == ESP_ERR_NO_MEM) return "Insufficient memory to initialize USB.";
    if (err == ESP_ERR_MSC_STALL) return "USB transfer stalled. Check the cable and enclosure power.";
    if (err == ESP_ERR_NOT_SUPPORTED) return "Unsupported USB interface. Use USB mass storage with bulk-only transport.";
    return "USB initialization failed before filesystem detection. Check power, cable and USB bulk-only support.";
}
}

void usb_diagnostics(char* out, size_t size) {
    const auto state=s_state.load();
    if (state==UsbState::Waiting || state==UsbState::Disconnected || state==UsbState::Ejected ||
        !attempt.load()) { out[0]=0; return; }
    const uint32_t id=bridge.load(), sense=senseCode.load();
    char detail[32]="";
    if (sense!=UsbStartup::noSense)
        snprintf(detail,sizeof(detail)," | SCSI %02X/%02X/%02X",unsigned(sense>>16),
                 unsigned((sense>>8)&255),unsigned(sense&255));
    uint32_t ms=state==UsbState::Mounting ? millis()-started.load() : duration.load();
    snprintf(out,size,"%04X:%04X | %s | attempt %u/%u | %us | 0x%X%s",
             unsigned(id>>16),unsigned(id&65535),stage.load(),attempt.load(),UsbStartup::limit,
             unsigned(ms/1000),unsigned(lastError.load()),detail);
}

extern "C" esp_err_t __real_usb_host_interface_claim(usb_host_client_handle_t,usb_device_handle_t,uint8_t,uint8_t);
extern "C" esp_err_t __wrap_usb_host_interface_claim(usb_host_client_handle_t client,usb_device_handle_t dev,
                                                     uint8_t iface,uint8_t alt) {
    const usb_device_desc_t* desc=nullptr;
    if (s_state.load()==UsbState::Mounting && usb_host_get_device_descriptor(dev,&desc)==ESP_OK && desc)
        bridge.store((uint32_t(desc->idVendor)<<16)|desc->idProduct);
    return __real_usb_host_interface_claim(client,dev,iface,alt);
}
// Only the command phase is 31 bytes. Never modify outgoing sector data.
extern "C" esp_err_t __real_msc_bulk_transfer(msc_device_t*,uint8_t*,size_t,msc_endpoint_t);
extern "C" esp_err_t __wrap_msc_bulk_transfer(msc_device_t* dev,uint8_t* data,size_t size,msc_endpoint_t ep) {
    if (ep==MSC_EP_OUT && size==31) {
        uint8_t packet[31];
        if (!UsbStartup::prepareCommand(packet,data)) return ESP_ERR_NOT_SUPPORTED;
        if (packet[15]==0x2a) {
            const bool fsinfo = s_vfs && fat_info_sector &&
                UsbStartup::writeWithin(packet, fat_info_sector, 1);
            if (UsbStartup::protectedId(bridge.load()) ||
                (!fsinfo && !UsbStartup::writeWithin(packet, volume_start, volume_count)))
                return ESP_ERR_NOT_SUPPORTED;
        }
        return __real_msc_bulk_transfer(dev,packet,sizeof(packet),ep);
    }
    return __real_msc_bulk_transfer(dev,data,size,ep);
}
extern "C" esp_err_t __real_scsi_cmd_inquiry(msc_host_device_handle_t);
extern "C" esp_err_t __wrap_scsi_cmd_inquiry(msc_host_device_handle_t dev) {
    if (attempt.load()==1 && UsbStartup::protectedId(bridge.load())) {
        stage.store("Waiting for enclosure power");
        if (!wait_connected(2500)) return ESP_ERR_INVALID_STATE;
    }
    stage.store("Drive identification");
    return __real_scsi_cmd_inquiry(dev);
}
extern "C" esp_err_t __real_scsi_cmd_unit_ready(msc_host_device_handle_t);
extern "C" esp_err_t __wrap_scsi_cmd_unit_ready(msc_host_device_handle_t dev) {
    if (s_state.load()==UsbState::Mounting) stage.store("Disk readiness");
    return __real_scsi_cmd_unit_ready(dev);
}
extern "C" esp_err_t __real_scsi_cmd_read_capacity(msc_host_device_handle_t,uint32_t*,uint32_t*);
extern "C" esp_err_t __wrap_scsi_cmd_read_capacity(msc_host_device_handle_t dev,uint32_t* size,uint32_t* count) {
    stage.store("Disk capacity");
    return __real_scsi_cmd_read_capacity(dev,size,count);
}
extern "C" esp_err_t __real_scsi_cmd_sense(msc_host_device_handle_t, scsi_sense_data_t*);
extern "C" esp_err_t __wrap_scsi_cmd_sense(msc_host_device_handle_t dev, scsi_sense_data_t* sense) {
    *sense = {};
    const auto result = __real_scsi_cmd_sense(dev, sense);
    if (result == ESP_OK && s_state.load()==UsbState::Mounting) {
        senseCode.store((uint32_t(sense->key)<<16)|(uint32_t(sense->code)<<8)|sense->code_q);
    }
    return result;
}

static void mount_device(uint8_t address) {
    if (s_device || s_teardown_failed) return;
    Serial.println("[USB] MSC device detected.");
    issue.store("");
    bridge.store(0);
    started.store(millis());
    duration.store(0);
    s_state.store(UsbState::Mounting);
    esp_err_t err;
    for (unsigned n=1; ; ++n) {
        attempt.store(n);
        stage.store("USB interface");
        senseCode.store(UsbStartup::noSense);
        err=msc_host_install_device(address,&s_device);
        duration.store(millis()-started.load());
        lastError.store(err);
        if (err==ESP_OK) break;
        s_device=nullptr;
        char diag[144];
        usb_diagnostics(diag,sizeof(diag));
        Serial.printf("[USB] %s\n",diag);
        const bool transient=err==ESP_ERR_TIMEOUT || err==ESP_FAIL ||
            err==ESP_ERR_MSC_STALL || err==ESP_ERR_MSC_INTERNAL || err==ESP_ERR_INVALID_RESPONSE;
        const unsigned delayMs=UsbStartup::backoff(n);
        if (interrupted() || !UsbStartup::retry(n,duration.load()+delayMs,senseCode.load(),transient) ||
            !wait_connected(delayMs) || millis()-started.load()>=UsbStartup::budget) break;
    }
    if (err!=ESP_OK) {
        issue.store(startup_failure(err,senseCode.load()));
        s_state.store(interrupted() ? UsbState::Disconnected :
            (senseCode.load()>>16)==2 ? UsbState::NotReady : UsbState::MountFailed);
        return;
    }
    stage.store("Drive geometry");
    msc_host_device_info_t info{};
    err = msc_host_get_device_info(s_device, &info);
    lastError.store(err);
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
    stage.store("Partition detection");
    bridge.store((uint32_t(info.idVendor)<<16)|info.idProduct);
    const auto probe = s_reader.mount([](uint32_t sector, void* data) {
        if (scsi_cmd_read10(s_device, static_cast<uint8_t*>(data), sector, 1, 512) != ESP_OK) return false;
        if (!sector) describe_layout(static_cast<const uint8_t*>(data), specs.device_bytes / 512);
        return true;
    }, sectors);
    const bool exfat=probe==NtfsReader::Probe::Exfat;
    // Keep this enclosure entirely off write-capable VFS paths. A damaged
    // partition table must never trigger a fallback to its EFI partition.
    const bool protectedBridge=UsbStartup::protectedId(bridge.load());
    if (protectedBridge && !exfat && probe!=NtfsReader::Probe::Ntfs) {
        issue.store("Protected enclosure. No compatible read-only NTFS or exFAT volume detected.");
        if (release_device()) s_state.store(UsbState::MountFailed);
        return;
    }
    if (!protectedBridge && exfat && s_reader.cluster_bytes()<=16*1024*1024) {
        volume_start=s_reader.start_sector();
        volume_count=s_reader.capacity()/512;
        specs.start_sector=volume_start;
        specs.cluster_bytes=s_reader.cluster_bytes();
        specs.format="exFAT";
        can_write=true;
        special=volume_begin(false,false,volume_count,transfer);
    } else if (!exfat && probe!=NtfsReader::Probe::Ntfs && inspect_ext(sectors)) {
        special=volume_begin(true,false,volume_count,transfer);
        if (!special) {
            issue.store("Incompatible ext4 volume. No changes made.");
            if (release_device()) s_state.store(UsbState::MountFailed);
            return;
        }
    }
    if (special) {
        specs.write_capable=can_write;
    } else if (probe == NtfsReader::Probe::Ntfs || exfat) {
        s_ntfs = true;
        s_total = s_reader.capacity();
        specs.format = probe == NtfsReader::Probe::Exfat ? "exFAT" : "NTFS";
        specs.write_capable=!protectedBridge && !exfat && s_reader.cluster_bytes()==4096;
        specs.cluster_bytes = s_reader.cluster_bytes();
        specs.start_sector = s_reader.start_sector();
    } else if (probe == NtfsReader::Probe::FatCandidate) {
        specs.write_capable=true;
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

    if (s_vfs) {
        // FAT tables and data are writable. Never allow a FAT write to the MBR,
        // partition boot record or its backup. Only FSInfo needs reserved space.
        FATFS* fs = nullptr;
        DWORD available = 0;
        if (f_getfree("0:", &available, &fs) == FR_OK && fs && fs->n_fatent >= 2 &&
            fs->fatbase > fs->volbase && fs->database > fs->fatbase) {
            const uint64_t end = uint64_t(fs->database) + uint64_t(fs->n_fatent-2)*fs->csize;
            if (end <= sectors && end > fs->database) {
                volume_start = fs->fatbase;
                volume_count = end - volume_start;
                if (fs->fs_type == FS_FAT32 && fs->fatbase - fs->volbase > 1)
                    fat_info_sector = fs->volbase + 1;
            }
        }
        if (!volume_count) {
            specs.write_capable = false;
            issue.store("Cannot verify FAT write boundaries. Writes blocked.");
        }
    }
    stage.store("Mounted");
    duration.store(millis()-started.load());
    s_generation.fetch_add(1);
    s_state.store(UsbState::Mounted);
    s_mounted_device.store(s_device);
    Serial.println(usb_read_only() ? "[USB] Volume mounted read-only." : "[USB] FAT volume mounted.");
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
    if (xTaskCreate(msc_app_task, "usb_mount", 12288, nullptr, 3, nullptr) != pdPASS) {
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
    if (special) {
        s_capacity_valid=volume_stats(&s_total,&s_free);
        s_capacity_tick=now;
        return;
    }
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
