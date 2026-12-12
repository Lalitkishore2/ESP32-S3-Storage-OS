#include "ntfs_reader.h"
#include <cassert>
#include <cstdio>
#include <cstring>

static uint8_t disk[128][512];
static FILE* image;
static bool sector(uint32_t lba, void* dst) {
    if (image) return !fseek(image, lba*512L, SEEK_SET) && fread(dst,512,1,image)==1;
    assert(lba < 128);
    memcpy(dst, disk[lba], 512);
    return true;
}
static void put(uint8_t* p, uint64_t v, int n=4) {
    while (n--) { *p++ = v; v >>= 8; }
}
static void seal(uint8_t* entry) {
    uint16_t sum = 0;
    for (unsigned i=0; i<96; ++i)
        if (i!=2 && i!=3) sum = ((sum>>1)|(sum<<15))+entry[i];
    put(entry+2,sum,2);
}
static bool count(const NtfsReader::Entry& e, void* ctx) {
    assert(!strcmp(e.name,"log") && e.size==520 && !e.directory);
    ++*static_cast<int*>(ctx);
    return true;
}
int main(int argc, char** argv) {
    NtfsReader reader{};
    int entries = 0;
    if (argc==2) {
        image = fopen(argv[1],"rb");
        assert(image && !fseek(image,0,SEEK_END));
        assert(reader.mount(sector,ftell(image)/512)==NtfsReader::Probe::Exfat);
        assert(reader.list("/",count,&entries) && entries==0);
        fclose(image);
        return 0;
    }
    auto b = disk[0];
    memcpy(b+3,"EXFAT   ",8);
    put(b+510,0xaa55,2);
    put(b+72,128,8);
    put(b+80,24);
    put(b+84,1);
    put(b+88,25);
    put(b+92,103);
    put(b+96,2);
    put(b+104,256,2);
    b[108]=9;
    b[110]=1;
    uint32_t sum = 0;
    for (int i=0;i<11*512;++i)
        if (i!=106 && i!=107 && i!=112) sum=((sum>>1)|(sum<<31))+disk[i/512][i%512];
    for (int i=0;i<512;i+=4) put(disk[11]+i,sum);
    put(disk[24]+8,0xffffffff);
    put(disk[24]+12,5);
    put(disk[24]+20,0xffffffff);
    auto row = disk[25];
    row[0]=0x85;
    row[1]=2;
    row[32]=0xc0;
    row[33]=1;
    row[35]=3;
    put(row+40,515,8);
    put(row+52,3);
    put(row+56,520,8);
    row[64]=0xc1;
    row[66]='l';
    row[68]='o';
    row[70]='g';
    seal(row);
    disk[26][511]='A';
    memcpy(disk[28],"BCD!!!!!",8);
    memcpy(disk[27],"XYZ!!!!!",8);
    assert(reader.mount(sector,128)==NtfsReader::Probe::Exfat);
    assert(reader.list("/",count,&entries) && entries==1);
    uint64_t size;
    char data[9];
    assert(reader.open("/log",size) && size==520);
    assert(reader.read(511,data,9) && !memcmp(data,"ABCD\0\0\0\0\0",9));
    assert(!reader.read(512,data,9));
    put(disk[24]+12,999);
    assert(reader.open("/log",size) && !reader.read(511,data,9));
    row[33]=3;
    seal(row);
    assert(reader.open("/log",size) && reader.read(511,data,9) && !memcmp(data,"AXYZ\0\0\0\0\0",9));
    row[2]^=1;
    assert(!reader.open("/log",size));
    assert(reader.mount(sector,127)==NtfsReader::Probe::Unsupported);
    b[106]=2;
    assert(reader.mount(sector,128)==NtfsReader::Probe::Unsupported);
    b[106]=0;
    disk[11][511]^=1;
    assert(reader.mount(sector,128)==NtfsReader::Probe::Unsupported);
    puts("PASS exFAT reads and corruption checks");
}
