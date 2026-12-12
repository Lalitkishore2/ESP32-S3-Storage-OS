#include "ntfs_reader.h"
#include <string.h>

namespace {
using Byte = uint8_t;
uint64_t le(const Byte* p, unsigned n) {
    uint64_t v = 0;
    while (n) v = (v << 8) | p[--n];
    return v;
}
unsigned u16(const Byte* p) { return le(p, 2); }
uint32_t u32(const Byte* p) { return le(p, 4); }
uint64_t u64(const Byte* p) { return le(p, 8); }

uint32_t crc(uint32_t v, const Byte* p, unsigned n) {
    while (n--) {
        v ^= *p++;
        for (int i = 0; i < 8; ++i) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
    }
    return v;
}

bool fixup(Byte* p, unsigned size, const char* magic) {
    unsigned usa = u16(p + 4), count = u16(p + 6);
    if (memcmp(p, magic, 4) || count != size / 512 + 1 || usa < 8 || usa + 2 * count > 510) return false;
    for (unsigned i = 1; i < count; ++i) {
        Byte* end = p + i * 512 - 2;
        if (u16(end) != u16(p + usa)) return false;
        memcpy(end, p + usa + 2 * i, 2);
    }
    return true;
}

unsigned unitSize(Byte code, unsigned cluster) {
    if (code >= 244) return 1u << (256 - code);
    return code < 128 ? code * cluster : 0;
}
bool validSize(unsigned n) { return n >= 512 && n <= 4096 && !(n & (n - 1)); }
bool ntfs(const Byte* sector) { return !memcmp(sector + 3, "NTFS    ", 8); }
}

NtfsReader::Probe NtfsReader::mount(Sector sector, uint32_t sectors) {
    sector_ = sector;
    Byte* b = scratch_;
    const auto bad = Probe::Unsupported;
    if (!sectors || !sector(0, b) || u16(b + 510) != 0xaa55) return bad;
    if (ntfs(b)) return volume(0, sectors) ? Probe::Ntfs : bad;
    if (!memcmp(b + 3, "EXFAT   ", 8)) return bad;
    if (!memcmp(b + 54, "FAT", 3) || !memcmp(b + 82, "FAT", 3)) return Probe::FatCandidate;

    uint64_t first = 0, count = 0;
    bool gpt = false;
    for (unsigned i = 446; i < 510; i += 16) {
        if (b[i + 4] == 0xee) gpt = true;
        if (b[i + 4] == 7 && !first) {
            first = u32(b + i + 8);
            count = u32(b + i + 12);
        }
    }
    if (gpt) {
        // Only Microsoft Basic Data, never an EFI system partition.
        const Byte basic[] = {0xa2,0xa0,0xd0,0xeb,0xe5,0xb9,0x33,0x44,0x87,0xc0,0x68,0xb6,0xb7,0x26,0x99,0xc7};
        if (sectors < 3 || !sector(1, b) || memcmp(b, "EFI PART", 8)) return bad;
        unsigned header = u32(b + 12);
        uint32_t checksum = u32(b + 16);
        memset(b + 16, 0, 4);
        if (header < 92 || header > 512 || ~crc(~0u, b, header) != checksum || u64(b + 24) != 1) return bad;
        uint64_t table = u64(b + 72), low = u64(b + 40), high = u64(b + 48);
        unsigned entries = u32(b + 80);
        if (!entries || entries > 1024 || u32(b + 84) != 128 || table < 2 ||
            table >= sectors || table + (entries + 3) / 4 > low || high >= sectors || low > high) return bad;
        checksum = u32(b + 88);
        uint32_t running = ~0u;
        first = count = 0;
        for (unsigned i = 0; i < entries; ++i) {
            if (!(i % 4) && !sector(table + i / 4, b)) return bad;
            Byte* e = b + 128 * (i % 4);
            running = crc(running, e, 128);
            if (first || memcmp(e, basic, 16)) continue;
            uint64_t start = u64(e + 32), end = u64(e + 40);
            if (start < low || end > high || end < start || !sector(start, block_)) return bad;
            if (ntfs(block_)) {
                first = start;
                count = end - start + 1;
            }
        }
        if (~running != checksum || !first) return bad;
    } else if (!first) return Probe::FatCandidate;
    if (!count || first >= sectors || count > sectors - first) return bad;
    return volume(first, count) ? Probe::Ntfs : bad;
}

bool NtfsReader::volume(uint32_t base, uint32_t sectors) {
    base_ = base;
    Byte* b = scratch_;
    if (!sector_(base, b) || !ntfs(b) || u16(b + 510) != 0xaa55 || u16(b + 11) != 512 ||
        !b[13] || (b[13] & (b[13] - 1)) || u64(b + 40) > sectors) return false;
    bytes_ = u64(b + 40) * 512;
    cluster_ = b[13] * 512;
    recordSize_ = unitSize(b[64], cluster_);
    indexSize_ = unitSize(b[68], cluster_);
    uint64_t location = u64(b + 48);
    if (!validSize(recordSize_) || !validSize(indexSize_) || location >= bytes_ / cluster_) return false;
    return raw(location * cluster_, record_, recordSize_) && fixup(record_, recordSize_, "FILE") &&
           attribute(0x80, mft_) && !mft_.resident && record(5) && (record_[22] & 2);
}

bool NtfsReader::raw(uint64_t offset, void* data, size_t length) {
    if (offset > bytes_ || length > bytes_ - offset) return false;
    Byte* out = static_cast<Byte*>(data);
    while (length) {
        unsigned skip = offset % 512;
        size_t n = 512 - skip;
        if (n > length) n = length;
        if (!sector_(base_ + offset / 512, scratch_)) return false;
        memcpy(out, scratch_ + skip, n);
        offset += n;
        out += n;
        length -= n;
    }
    return true;
}

// Copy the resident payload or mapping pairs before reusing the FILE buffer.
bool NtfsReader::attribute(uint32_t type, Stream& s) {
    unsigned used = u32(record_ + 24), pos = u16(record_ + 20);
    if (used > recordSize_ || pos < 42 || pos > used) return false;
    while (used - pos >= 24) {
        const Byte* a = record_ + pos;
        unsigned len = u32(a + 4);
        if (len < 24 || len > used - pos) return false;
        pos += len;
        if (u32(a) != type) continue;
        unsigned name = u16(a + 10);
        if (type == 0x80) {
            if (a[9]) continue;
        } else if (a[9] != 4 || name + 8 > len || memcmp(a + name, "$\0I\0" "3\0" "0\0", 8)) continue;
        if (u16(a + 12)) return false; // encrypted, compressed or sparse
        s.resident = !a[8];
        unsigned start;
        if (s.resident) {
            start = u16(a + 20);
            s.size = s.length = u32(a + 16);
            if (start < 24 || start > len || s.length > len - start) return false;
        } else {
            if (len < 64 || u64(a + 16) || u64(a + 48) != u64(a + 56)) return false;
            start = u16(a + 32);
            if (start < 64 || start >= len) return false;
            s.size = u64(a + 48);
            s.length = len - start;
            if (s.size > bytes_) return false;
        }
        memcpy(s.data, a + start, s.length);
        return true;
    }
    return false;
}


bool NtfsReader::fetch(const Stream& s, uint64_t offset, void* data, size_t length) {
    if (offset > s.size || length > s.size - offset) return false;
    if (!length) return true;
    if (s.resident) {
        memcpy(data, s.data + offset, length);
        return true;
    }
    auto out = static_cast<Byte*>(data);
    int64_t lcn = 0;
    for (unsigned i = 0; i < s.length && s.data[i];) {
        unsigned code = s.data[i++], n = code & 15, d = code >> 4;
        if (!n || !d || n > 5 || d > 5 || i + n + d > s.length) return false;
        uint64_t clusters = le(s.data + i, n);
        i += n;
        int64_t delta = le(s.data + i, d);
        i += d;
        if (s.data[i-1] & 128) delta -= int64_t(1) << (8 * d);
        lcn += delta;
        if (!clusters || lcn < 0 || lcn + clusters > bytes_ / cluster_) return false;
        uint64_t span = clusters * cluster_;
        if (offset >= span) {
            offset -= span;
            continue;
        }
        size_t take = length;
        if (span - offset < length) take = span - offset;
        if (!raw(lcn * cluster_ + offset, out, take)) return false;
        length -= take;
        if (!length) return true;
        out += take;
        offset = 0;
    }
    return false;
}

bool NtfsReader::record(uint64_t ref) {
    uint64_t id = ref & 0xffffffffffffULL;
    return fetch(mft_, id * recordSize_, record_, recordSize_) && fixup(record_, recordSize_, "FILE") &&
           (record_[22] & 1) && (!(ref >> 48) || u16(record_ + 16) == (ref >> 48));
}

namespace {
bool decodeName(const Byte* p, unsigned chars, char (&name)[256]) {
    unsigned at = 0;
    for (unsigned i = 0; i < chars; ++i) {
        unsigned c = u16(p + 2 * i);
        if (c < 32 || c == '/' || c == '\\' || (c >= 0xd800 && c <= 0xdfff)) return false;
        unsigned n = c < 128 ? 1 : c < 2048 ? 2 : 3;
        if (at + n >= sizeof(name)) return false;
        if (n == 3) name[at++] = 0xe0 | (c >> 12);
        if (n >= 2) name[at++] = (n == 3 ? 0x80 : 0xc0) | ((c >> 6) & 63);
        name[at++] = n == 1 ? c : 0x80 | (c & 63);
    }
    name[at] = 0;
    return at != 0;
}
}

// Walk only children referenced by the live $I30 tree. Bound malformed cycles.
bool NtfsReader::directory(Visit visit, void* context) {
    if (!(record_[22] & 2) || !attribute(0x90, value_) || !value_.resident ||
        value_.length < 32 || u32(value_.data) != 0x30 || u32(value_.data + 8) != indexSize_) return false;
    const Byte* header = value_.data + 16;
    unsigned remaining = value_.length - 16, pending = 0, blocks = 0;
    for (;;) {
        unsigned pos = u32(header), used = u32(header + 4);
        if (pos < 16 || used > remaining || pos > used) return false;
        while (true) {
            if (used - pos < 16) return false;
            const Byte* item = header + pos;
            unsigned length = u16(item + 8), key = u16(item + 10), flags = u16(item + 12);
            unsigned overhead = (flags & 1) ? 24 : 16;
            if (length < overhead || length > used - pos || key > length - overhead) return false;
            pos += length;
            if (flags & 1) {
                if (pending == 512) return false;
                pending_[pending++] = u64(item + length - 8);
            }
            if (flags & 2) break;
            const Byte* fn = item + 16;
            if (key < 66 || 66u + fn[64] * 2u > key) return false;
            Entry entry;
            entry.reference = u64(item);
            uint32_t attrs = u32(fn + 56);
            if ((entry.reference & 0xffffffffffffULL) < 16 || fn[65] == 2 ||
                (attrs & 0x4e04) || !decodeName(fn + 66, fn[64], entry.name)) continue;
            entry.directory = attrs & 0x10000000;
            entry.size = u64(fn + 48);
            if (!visit(entry, context)) return true;
        }
        if (!pending) return true;
        if (!blocks && !attribute(0xa0, allocation_)) return false;
        uint64_t vcn = pending_[--pending];
        unsigned unit = cluster_ > indexSize_ ? 512 : cluster_;
        if (++blocks > 512 || vcn >= allocation_.size / unit ||
            !fetch(allocation_, vcn * unit, block_, indexSize_) ||
            !fixup(block_, indexSize_, "INDX") || u64(block_ + 16) != vcn) return false;
        header = block_ + 24;
        remaining = indexSize_ - 24;
    }
}

bool NtfsReader::resolve(const char* path) {
    if (!record(5)) return false;
    while (*path) {
        if (*path++ != '/') return false;
        if (!*path) break;
        struct Match { const char* name; size_t n; uint64_t ref; } match{path, strcspn(path, "/"), 0};
        if (!directory([](const Entry& entry, void* ctx) {
                auto& m = *static_cast<Match*>(ctx);
                if (strlen(entry.name) != m.n || memcmp(entry.name, m.name, m.n)) return true;
                m.ref = entry.reference;
                return false;
            }, &match) || !match.ref || !record(match.ref)) return false;
        path += match.n;
    }
    return true;
}

bool NtfsReader::list(const char* path, Visit visit, void* context) {
    return resolve(path) && directory(visit, context);
}

bool NtfsReader::open(const char* path, uint64_t& size) {
    if (!resolve(path) || (record_[22] & 2) || !attribute(0x80, value_)) return false;
    size = value_.size;
    return true;
}

bool NtfsReader::read(uint64_t offset, void* data, size_t length) {
    return fetch(value_, offset, data, length);
}
