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
    exfat_ = false;
    hibernated_ = false;
    const auto identify = [&](uint32_t start, uint32_t count) {
        if (!sector(start, scratch_)) return Probe::Unsupported;
        if (!memcmp(scratch_ + 3, "EXFAT   ", 8))
            return exMount(start, count) ? Probe::Exfat : Probe::Unsupported;
        return volume(start, count) ? Probe::Ntfs : Probe::Unsupported;
    };
    Byte* b = scratch_;
    const auto bad = Probe::Unsupported;
    if (!sectors || !sector(0, b) || u16(b + 510) != 0xaa55) return bad;
    if (ntfs(b)) return volume(0, sectors) ? Probe::Ntfs : bad;
    if (!memcmp(b + 3, "EXFAT   ", 8)) return identify(0, sectors);
    if (!memcmp(b + 54, "FAT", 3) || !memcmp(b + 82, "FAT", 3)) return Probe::FatCandidate;

    uint64_t first = 0, count = 0;
    bool gpt = false, fat = false, has07 = false;
    for (unsigned i = 446; i < 510; i += 16) {
        if (b[i + 4] == 0xee) gpt = true;
        const auto type = b[i + 4];
        if (type == 7) has07 = true;
        if (type == 1 || type == 4 || type == 6 || type == 11 || type == 12 || type == 14) fat = true;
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
            if (ntfs(block_) || !memcmp(block_ + 3, "EXFAT   ", 8)) {
                first = start;
                count = end - start + 1;
            }
        }
        if (~running != checksum || !first) return bad;
    } else {
        // Skip unrelated type-07 partitions, including hidden recovery volumes.
        first = 0;
        for (unsigned i = 446; i < 510; i += 16) {
            if (b[i+4] != 7) continue;
            const uint32_t start = u32(b+i+8), length = u32(b+i+12);
            if (!start || start >= sectors || !length || length > sectors-start ||
                !sector(start, block_)) return bad;
            if (ntfs(block_) || !memcmp(block_+3, "EXFAT   ", 8)) {
                first = start;
                count = length;
                break;
            }
        }
        if (!first) return fat || !has07 ? Probe::FatCandidate : bad;
    }
    if (!count || first >= sectors || count > sectors - first) return bad;
    return identify(first, count);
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
            if (fn[64] == 12) {
                bool match = true;
                for (unsigned j = 0; j < 12; ++j)
                    if ((u16(fn + 66 + j * 2) | 32) != unsigned("hiberfil.sys"[j])) match = false;
                if (match) hibernated_ = true;
            }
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
    if (exfat_) {
        ExFile dir{};
        return exResolve(path, dir) && exWalk(dir, visit, context, nullptr, 0, nullptr);
    }
    return resolve(path) && directory(visit, context);
}

bool NtfsReader::open(const char* path, uint64_t& size) {
    if (exfat_) {
        if (!exResolve(path, opened_) || opened_.directory) return false;
        cached_cluster_ = opened_.first;
        cached_index_ = 0;
        size = opened_.size;
        return true;
    }
    if (!resolve(path) || (record_[22] & 2) || !attribute(0x80, value_)) return false;
    size = value_.size;
    return true;
}

bool NtfsReader::workspace(uint32_t& first, uint32_t& count) {
    // Restrict writes to one fully allocated, contiguous data stream on a clean
    // NTFS 3.1 data volume. Guard clusters are outside the exported extent.
    constexpr unsigned payload = 16384, clusters = payload / 8 + 2;
    if (exfat_ || cluster_ != 4096 || !record(3)) return false;
    auto resident = [&](unsigned type, unsigned minimum) -> const Byte* {
        unsigned used = u32(record_ + 24), p = u16(record_ + 20);
        if (used > recordSize_ || p < 42 || p > used) return nullptr;
        while (used - p >= 24) {
            const Byte* a = record_ + p;
            unsigned len = u32(a + 4);
            if (len < 24 || len > used - p) return nullptr;
            if (u32(a) == type) {
                unsigned off = u16(a + 20);
                if (a[8] || a[9] || off < 24 || off > len || u32(a+16) < minimum ||
                    u32(a+16) > len - off) return nullptr;
                return a + off;
            }
            p += len;
        }
        return nullptr;
    };
    const Byte* info = resident(0x70, 12);
    if (!info || info[8] != 3 || info[9] != 1 || u16(info + 10)) return false;
    // Complete the root walk even after locating the file, including system entries.
    if (!list("/", [](const Entry&, void*) { return true; }, nullptr) || hibernated_) return false;
    uint64_t size = 0;
    if (!open("/HUBSTORE.IMG", size) || size != clusters * 4096 ||
        value_.resident || u16(record_ + 18) != 1 || u64(record_ + 32)) return false;
    const Byte* standard = resident(0x10, 36);
    if (!standard || (u32(standard + 32) & ~0xa0u)) return false;
    // Reject attribute lists, named streams, reparse data and partial extents.
    unsigned used = u32(record_ + 24), p = u16(record_ + 20), streams = 0;
    while (used - p >= 8 && u32(record_ + p) != 0xffffffffu) {
        const Byte* a = record_ + p;
        unsigned len = u32(a + 4), type = u32(a);
        if (len < 24 || len > used - p || type == 0x20 || type == 0xc0) return false;
        if (type == 0x80 && (++streams != 1 || len < 64 || a[8] != 1 || a[9] ||
            u64(a+24) != clusters-1 || u64(a+40) != size)) return false;
        p += len;
    }
    if (streams != 1 || used - p < 4 || u32(record_ + p) != 0xffffffffu) return false;
    const Byte* run = value_.data;
    unsigned n = run[0] & 15, d = run[0] >> 4;
    if (!n || n > 4 || !d || d > 5 || 1+n+d >= value_.length || run[1+n+d] ||
        (run[n+d] & 128) || le(run+1,n) != clusters) return false;
    uint64_t start = le(run+1+n,d);
    if (!start || start + clusters > bytes_ / cluster_) return false;
    if (!record(6) || !attribute(0x80, allocation_) ||
        !fetch(allocation_, start / 8, block_, ((start & 7) + clusters + 7) / 8)) return false;
    for (unsigned i = start & 7; i < (start & 7) + clusters; ++i)
        if (!(block_[i/8] & (1u << (i%8)))) return false;
    uint32_t lba = base_ + start * 8;
    if (!sector_(lba, scratch_) || memcmp(scratch_, "StorageOS.begin.v1", 19) ||
        !sector_(lba+8+payload, scratch_) || memcmp(scratch_, "StorageOS.end.v1", 17) ||
        !sector_(lba+8, scratch_) || memcmp(scratch_+3, "EXFAT   ", 8) ||
        u64(scratch_+72) != payload || scratch_[108] != 9 || scratch_[109] != 3 ||
        u16(scratch_+106) || u16(scratch_+510) != 0xaa55) return false;
    first = lba + 8;
    count = payload;
    return true;
}

bool NtfsReader::read(uint64_t offset, void* data, size_t length) {
    if (exfat_) return exRead(offset, data, length);
    return fetch(value_, offset, data, length);
}

// Read-only exFAT, 512-byte sectors. Reuse the existing serialized reader's
// scratch space. No filesystem writes, repair, journal replay or allocation.
bool NtfsReader::exMount(uint32_t start, uint32_t sectors) {
    Byte* b = scratch_;
    if (u16(b+510) != 0xaa55 || b[108] != 9 || b[109] > 16 || b[110] != 1 ||
        u16(b+104) != 0x100 || (u16(b+106) & 7)) return false;
    const uint64_t volumeSize = u64(b+72);
    const uint32_t fatLength = u32(b+84);
    fat_ = u32(b+80);
    heap_ = u32(b+88);
    clusters_ = u32(b+92);
    root_ = u32(b+96);
    cluster_ = 512u << b[109];
    if (!clusters_ || clusters_ > 0xfffffff5u || volumeSize > sectors ||
        fat_ < 24 || uint64_t(fatLength)*128 < uint64_t(clusters_)+2 ||
        uint64_t(fat_)+fatLength > heap_ || root_ < 2 || root_-2 >= clusters_ ||
        heap_ + uint64_t(clusters_)*(cluster_/512) > volumeSize) return false;
    uint32_t sum = 0;
    for (unsigned sector = 0; sector < 11; ++sector) {
        if (sector && !sector_(start+sector, b)) return false;
        for (unsigned i = 0; i < 512; ++i) {
            if (!sector && (i == 106 || i == 107 || i == 112)) continue;
            sum = ((sum >> 1) | (sum << 31)) + b[i];
        }
    }
    if (!sector_(start+11, b)) return false;
    for (unsigned i = 0; i < 512; i += 4)
        if (u32(b+i) != sum) return false;
    bytes_ = volumeSize*512;
    base_ = start;
    exfat_ = true;
    return true;
}

bool NtfsReader::exNext(uint32_t& c, bool contiguous) {
    if (c < 2 || c-2 >= clusters_) return false;
    if (contiguous) ++c;
    else {
        if (!sector_(base_+fat_+c/128, scratch_)) return false;
        const uint32_t next = u32(scratch_ + (c%128)*4);
        if (next == c) return false;
        c = next;
    }
    return c >= 2 && c-2 < clusters_;
}

bool NtfsReader::exWalk(const ExFile& dir, Visit visit, void* context,
                        const char* name, size_t length, ExFile* found) {
    if (!dir.directory || dir.first < 2 || dir.first-2 >= clusters_) return false;
    uint32_t c = dir.first;
    unsigned remaining = 0, used = 0;
    // Bound directory traversal even on a cyclic or corrupt chain.
    for (unsigned n = 0; n < 4096 && uint64_t(n)*512 < dir.initialized; ++n) {
        unsigned within = n % (cluster_/512);
        if (n && !within && !exNext(c, dir.contiguous))
            return !remaining && !found && c == 0xffffffffu;
        if (!sector_(base_+heap_+(c-2)*(cluster_/512)+within, scratch_)) return false;
        for (unsigned i = 0; i < 512; i += 32) {
            const Byte* row = scratch_+i;
            if (!remaining) {
                if (!row[0]) return !found;
                if (row[0] != 0x85) continue;
                if (row[1] < 2 || row[1] > 18) return false;
                used = 0;
                remaining = 1+row[1];
            }
            memcpy(block_+used, row, 32);
            used += 32;
            if (--remaining) continue;
            uint16_t check = 0;
            for (unsigned j = 0; j < used; ++j)
                if (j != 2 && j != 3) check = ((check>>1) | (check<<15)) + block_[j];
            const Byte* stream = block_+32;
            unsigned chars = stream[3];
            if (check != u16(block_+2) || stream[0] != 0xc0 || !(stream[1]&1) ||
                !chars || 64+32*((chars+14)/15) != used || (u16(block_+4)&4)) continue;
            for (unsigned j = 0; j < chars; ++j) {
                const Byte* chunk = block_+64+32*(j/15);
                if (chunk[0] != 0xc1) return false;
                memcpy(record_+2*j, chunk+2+2*(j%15), 2);
            }
            Entry entry{};
            if (!decodeName(record_, chars, entry.name)) continue;
            ExFile f{u32(stream+20),u64(stream+24),u64(stream+8),
                     bool(stream[1]&2),bool(u16(block_+4)&16)};
            if (f.initialized > f.size || f.size > uint64_t(clusters_)*cluster_ ||
                (f.size && (f.first < 2 || f.first-2 >= clusters_)) ||
                (f.contiguous && f.size && f.size > uint64_t(clusters_-(f.first-2))*cluster_) ||
                (f.directory && (!f.size || f.size%cluster_ || f.initialized != f.size))) return false;
            if (found) {
                if (strlen(entry.name) != length || memcmp(name, entry.name, length)) continue;
                *found = f;
                return true;
            }
            entry.size = f.size;
            entry.directory = f.directory;
            if (!visit(entry, context)) return true;
        }
    }
    return !found && !remaining && dir.initialized <= 4096*512;
}

bool NtfsReader::exResolve(const char* path, ExFile& file) {
    file = {root_,bytes_,bytes_,false,true};
    while (*path) {
        if (*path++ != '/') return false;
        if (!*path) break;
        size_t length = strcspn(path, "/");
        ExFile next{};
        if (!exWalk(file, nullptr, nullptr, path, length, &next)) return false;
        file = next;
        path += length;
    }
    return true;
}

bool NtfsReader::exRead(uint64_t offset, void* data, size_t length) {
    if (offset > opened_.size || length > opened_.size-offset) return false;
    Byte* dst = static_cast<Byte*>(data);
    while (length) {
        if (offset >= opened_.initialized) {
            memset(dst, 0, length);
            return true;
        }
        const uint32_t index = offset/cluster_;
        if (index < cached_index_) {
            cached_index_ = 0;
            cached_cluster_ = opened_.first;
        }
        if (opened_.contiguous) {
            cached_cluster_ = opened_.first + index;
            cached_index_ = index;
        }
        if (index-cached_index_ > 65536) return false;
        while (cached_index_ < index) {
            uint32_t next = cached_cluster_;
            if (!exNext(next, false)) return false;
            cached_cluster_ = next;
            ++cached_index_;
        }
        const uint32_t lba = base_+heap_+(cached_cluster_-2)*(cluster_/512)+(offset%cluster_)/512;
        if (!sector_(lba, scratch_)) return false;
        size_t take = 512-offset%512;
        if (take > length) take = length;
        if (take > opened_.initialized-offset) take = opened_.initialized-offset;
        memcpy(dst, scratch_+offset%512, take);
        dst += take;
        offset += take;
        length -= take;
    }
    return true;
}
