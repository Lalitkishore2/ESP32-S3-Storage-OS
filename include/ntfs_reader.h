#pragma once
#include <stddef.h>
#include <stdint.h>

// Serialized by UsbStorageLock. Only the caller's sector read function is available.
class NtfsReader {
public:
    using Sector = bool (*)(uint32_t, void*);
    enum class Probe { FatCandidate, Unsupported, Ntfs, Exfat };
    struct Entry {
        uint64_t reference, size;
        bool directory;
        char name[256];
    };
    using Visit = bool (*)(const Entry&, void*); // false ends a successful walk
    Probe mount(Sector sector, uint32_t sectors);
    bool list(const char* path, Visit visit, void* context);
    bool open(const char* path, uint64_t& size);
    bool read(uint64_t offset, void* data, size_t length);
    // Resolve only the guarded exFAT payload. No NTFS metadata write interface.
    bool workspace(uint32_t& first, uint32_t& count);
    uint32_t start_sector() const { return base_; }
    uint32_t cluster_bytes() const { return cluster_; }
    uint64_t capacity() const { return bytes_; }

private:
    struct Stream {
        uint64_t size;
        unsigned length;
        bool resident;
        uint8_t data[4096];
    };
    struct ExFile {
        uint32_t first;
        uint64_t size, initialized;
        bool contiguous, directory;
    };
    bool exfat_, hibernated_;
    uint32_t fat_, heap_, clusters_, root_;
    ExFile opened_;
    uint32_t cached_cluster_, cached_index_;
    bool exMount(uint32_t start, uint32_t sectors);
    bool exNext(uint32_t& cluster, bool contiguous);
    bool exWalk(const ExFile& dir, Visit visit, void* context, const char* name, size_t length, ExFile* found);
    bool exResolve(const char* path, ExFile& file);
    bool exRead(uint64_t offset, void* data, size_t length);
    Sector sector_;
    uint32_t base_, cluster_, recordSize_, indexSize_;
    uint64_t bytes_;
    Stream mft_, allocation_, value_;
    uint8_t block_[4096], record_[4096], scratch_[512];
    uint64_t pending_[512];
    bool volume(uint32_t base, uint32_t sectors);
    bool raw(uint64_t offset, void* data, size_t length);
    bool fetch(const Stream&, uint64_t, void*, size_t);
    bool attribute(uint32_t type, Stream&);
    bool record(uint64_t ref);
    bool directory(Visit, void*);
    bool resolve(const char* path);
};
