#pragma once

#include "usb_msc.h"
#include <cstdio>

enum class StorageStatus { Ok, Busy, Unmounted, NotFound, InvalidPath, Exists, DiskFull, ReadOnly, IoError };

struct StorageResult {
    StorageStatus status;
    size_t bytes;
};

// Both classes hold the USB lifecycle lock until destruction. Create and
// destroy each handle on the same task. Keep transfer sessions bounded.
class StorageReader {
public:
    ~StorageReader();
    StorageStatus open(const char* path);
    StorageStatus seek(uint64_t offset);
    StorageResult read(void* buffer, size_t length);
    StorageStatus close();
    uint64_t size() const { return size_; }
private:
    UsbStorageLock lock_;
    FILE* file_{};
    NtfsReader* ntfs_{};
    uint64_t position_{};
    uint64_t size_{};
};

class StagedStorageFile {
public:
    ~StagedStorageFile();
    StorageStatus open(const char* path);
    StorageResult write(const void* buffer, size_t length);
    StorageStatus commit();
private:
    UsbStorageLock lock_;
    int fd_{-1};
    char temporary_[48]{};
    char destination_[280]{};
    bool failed_{};
};
