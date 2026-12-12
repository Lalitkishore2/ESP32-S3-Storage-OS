#include "ntfs_reader.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static FILE* image;
static bool sector(uint32_t lba, void* dst) {
    return !fseek(image, long(lba) * 512, SEEK_SET) && fread(dst, 1, 512, image) == 512;
}
int main(int argc, char** argv) {
    assert(argc == 3 || argc == 4);
    image = fopen(argv[1], "rb");
    assert(image && !fseek(image, 0, SEEK_END));
    NtfsReader reader;
    auto result = reader.mount(sector, ftell(image) / 512);
    if (argc == 4 && strcmp(argv[3], "reject")) {
        assert(result == NtfsReader::Probe::Ntfs);
        uint32_t first = 0, count = 0;
        if (!strcmp(argv[3], "deny")) {
            assert(!reader.workspace(first, count));
            fclose(image);
            return 0;
        }
        assert(reader.workspace(first, count) && count == 16384);
        FILE* source = fopen(argv[2], "rb");
        assert(source && !fseek(source, 4096, SEEK_SET));
        unsigned char a[512], b[512];
        for (unsigned i=0; i<count; ++i)
            assert(sector(first+i,a) && fread(b,1,512,source)==512 && !memcmp(a,b,512));
        fclose(source);
        fclose(image);
        printf("Workspace extent %u %u\n", first, count);
        return 0;
    }
    if (argc == 4) {
        assert(result == NtfsReader::Probe::Unsupported);
        fclose(image);
        puts("Rejected damaged partition table");
        return 0;
    }
    assert(result == NtfsReader::Probe::Ntfs);
    uint32_t start = 0, countBlocks = 0;
    assert(!reader.workspace(start, countBlocks));
    int count = 0;
    assert(reader.list("/", [](const NtfsReader::Entry&, void* p) {
        ++*static_cast<int*>(p);
        return true;
    }, &count));
    assert(count == 2 || count == 82);
    uint64_t size;
    char data[1501], expected[1501];
    assert(!reader.open("/missing", size));
    assert(reader.open("/Hello.txt", size) && size == 6);
    assert(reader.read(0, data, size) && !memcmp(data, "hello\n", 6));
    assert(!reader.read(1, data, size));
    assert(reader.open("/Large.bin", size));
    FILE* original = fopen(argv[2], "rb");
    assert(original);
    uint64_t offset = 0;
    while (size_t n = fread(expected, 1, sizeof(expected), original)) {
        assert(reader.read(offset, data, n) && !memcmp(data, expected, n));
        offset += n;
    }
    assert(offset == size && size > 4096);
    fclose(original);
    fclose(image);
    printf("NTFS OK, %d entries\n", count);
}
