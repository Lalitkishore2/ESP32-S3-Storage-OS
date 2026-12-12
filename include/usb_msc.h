#ifndef USB_MSC_H
#define USB_MSC_H

#include <Arduino.h>
#include <cstdint>
#include <cstddef>
#include "storage_path.h"

// Serializes USB VFS access with mount and teardown.
class UsbStorageLock {
public:
    UsbStorageLock();
    ~UsbStorageLock();
    explicit operator bool() const { return locked_; }
    UsbStorageLock(const UsbStorageLock&) = delete;
    UsbStorageLock& operator=(const UsbStorageLock&) = delete;
private:
    bool locked_;
};

bool usb_msc_init();
class NtfsReader;
// Access only while holding UsbStorageLock.
NtfsReader* usb_ntfs();
bool usb_read_only();
bool usb_set_write(bool on);
bool usb_open_workspace();
void usb_inspect_sector(const char* offset);
bool is_usb_mounted();
const char* usb_mount_state();
const char* usb_issue();
void usb_diagnostics(char* out, size_t size);
bool usb_eject();
uint32_t usb_media_generation();
uint64_t get_usb_total_bytes();
uint64_t get_usb_free_bytes();
void invalidate_usb_capacity();

struct StorageSpecs {
    bool write_capable;
    uint64_t device_bytes;
    uint32_t sector_bytes, cluster_bytes, start_sector;
    uint16_t vendor, product;
    char layout[160];
    char manufacturer[49], model[49];
    const char* format;
};
// Call while holding the storage lifecycle lock.
StorageSpecs usb_specs();
#endif
