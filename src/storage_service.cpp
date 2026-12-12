#include "ntfs_reader.h"
#include "storage_service.h"
#include "config.h"
#include <Arduino.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <inttypes.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace {
const char upload_dir[] = VFS_MOUNT_PATH "/STGHUB";

StorageStatus last_error() {
    if (!is_usb_mounted()) return StorageStatus::Unmounted;
    switch (errno) {
        case ENOENT: return StorageStatus::NotFound;
        case ENOSPC: return StorageStatus::DiskFull;
        case EEXIST: return StorageStatus::Exists;
        default: return StorageStatus::IoError;
    }
}
}

StorageReader::~StorageReader() {
    if (file_ || ntfs_) close();
}

StorageStatus StorageReader::open(const char* path) {
    if (!lock_) return StorageStatus::Busy;
    if (!is_usb_mounted()) return StorageStatus::Unmounted;
    if (file_ || ntfs_) return StorageStatus::Busy;

    char safe[280];
    if (!sanitize_storage_user_path(path, safe, sizeof(safe), false)) return StorageStatus::InvalidPath;
    if (auto reader = usb_ntfs()) {
        if (!reader->open(safe + sizeof(VFS_MOUNT_PATH) - 1, size_)) return StorageStatus::NotFound;
        position_ = 0;
        ntfs_ = reader;
        return StorageStatus::Ok;
    }
    struct stat status{};
    if (stat(safe, &status) != 0) return last_error();
    if (!S_ISREG(status.st_mode) || status.st_size < 0) return StorageStatus::InvalidPath;
    file_ = fopen(safe, "rb");
    if (!file_) return last_error();
    size_ = status.st_size;
    return StorageStatus::Ok;
}

StorageStatus StorageReader::seek(uint64_t offset) {
    if ((!file_ && !ntfs_) || !is_usb_mounted()) return StorageStatus::Unmounted;
    if (ntfs_ && offset <= size_) {
        position_ = offset;
        return StorageStatus::Ok;
    }
    if (offset > size_ || offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max())) {
        return StorageStatus::InvalidPath;
    }
    return fseeko(file_, static_cast<off_t>(offset), SEEK_SET) == 0 ? StorageStatus::Ok : last_error();
}

StorageResult StorageReader::read(void* buffer, size_t length) {
    if ((!file_ && !ntfs_) || !is_usb_mounted()) return {StorageStatus::Unmounted, 0};
    if (!buffer && length) return {StorageStatus::InvalidPath, 0};
    if (!length) return {StorageStatus::Ok, 0};
    if (ntfs_) {
        if (size_ - position_ < length) length = size_ - position_;
        if (!ntfs_->read(position_, buffer, length) || !is_usb_mounted())
            return {is_usb_mounted() ? StorageStatus::IoError : StorageStatus::Unmounted, 0};
        position_ += length;
        return {StorageStatus::Ok, length};
    }
    const size_t count = fread(buffer, 1, length, file_);
    const auto result = !is_usb_mounted() ? StorageStatus::Unmounted :
                        ferror(file_) ? StorageStatus::IoError : StorageStatus::Ok;
    return {result, count};
}

StorageStatus StorageReader::close() {
    if (ntfs_) {
        ntfs_ = nullptr;
        return is_usb_mounted() ? StorageStatus::Ok : StorageStatus::Unmounted;
    }
    if (!file_) return StorageStatus::IoError;
    FILE* file = file_;
    file_ = nullptr;
    if (fclose(file) != 0 || !is_usb_mounted()) return last_error();
    return StorageStatus::Ok;
}

StagedStorageFile::~StagedStorageFile() {
    if (fd_ >= 0 && ::close(fd_) != 0) Serial.println("[USB] Staged file close failed.");
    if (temporary_[0] && is_usb_mounted() && unlink(temporary_) != 0) {
        Serial.println("[USB] Could not remove interrupted upload from STGHUB.");
    }
}

StorageStatus StagedStorageFile::open(const char* path) {
    if (!lock_) return StorageStatus::Busy;
    if (!is_usb_mounted()) return StorageStatus::Unmounted;
    if (usb_read_only()) return StorageStatus::ReadOnly;
    if (fd_ >= 0 || temporary_[0]) return StorageStatus::Busy;
    if (!sanitize_storage_user_path(path, destination_, sizeof(destination_), false)) {
        return StorageStatus::InvalidPath;
    }

    struct stat status{};
    if (stat(destination_, &status) == 0) return StorageStatus::Exists;
    if (errno != ENOENT) return last_error();
    if (mkdir(upload_dir, 0700) != 0 && errno != EEXIST) return last_error();
    snprintf(temporary_, sizeof(temporary_), "%s/%08" PRIX32 ".TMP", upload_dir, esp_random());
    fd_ = ::open(temporary_, O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd_ < 0) {
        temporary_[0] = 0;
        return last_error();
    }
    failed_ = false;
    return StorageStatus::Ok;
}

StorageResult StagedStorageFile::write(const void* buffer, size_t length) {
    if (fd_ < 0 || !is_usb_mounted()) return {StorageStatus::Unmounted, 0};
    if ((!buffer && length) || length > static_cast<size_t>(std::numeric_limits<ssize_t>::max())) {
        failed_ = true;
        return {StorageStatus::InvalidPath, 0};
    }
    if (!length) return {StorageStatus::Ok, 0};
    const ssize_t written = ::write(fd_, buffer, length);
    if (written != static_cast<ssize_t>(length) || !is_usb_mounted()) {
        failed_ = true;
        return {written >= 0 && is_usb_mounted() ? StorageStatus::DiskFull : last_error(),
                written > 0 ? static_cast<size_t>(written) : 0};
    }
    return {StorageStatus::Ok, length};
}

StorageStatus StagedStorageFile::commit() {
    if (fd_ < 0 || !is_usb_mounted()) return StorageStatus::Unmounted;
    if (failed_) return StorageStatus::IoError;
    if (fsync(fd_) != 0) return last_error();

    const int fd = fd_;
    fd_ = -1;
    if (::close(fd) != 0 || !is_usb_mounted()) return last_error();
    struct stat status{};
    if (stat(destination_, &status) == 0) return StorageStatus::Exists;
    if (errno != ENOENT || rename(temporary_, destination_) != 0) return last_error();
    temporary_[0] = 0;
    invalidate_usb_capacity();
    return is_usb_mounted() ? StorageStatus::Ok : StorageStatus::Unmounted;
}
