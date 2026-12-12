#include "../../src/filesystems/volume.c"
#include <assert.h>
#include <stdio.h>

static FILE* image;
static unsigned writes;
static unsigned first;
static bool image_io(bool write,void* b,uint32_t at,uint32_t count) {
    assert(fseek(image,((long)first+at)*512,SEEK_SET)==0);
    if (!write) return fread(b,512,count,image)==count;
    ++writes;
    return fwrite(b,512,count,image)==count;
}
int main(int argc,char** argv) {
    assert(argc==3 || argc==5);
    bool ext=!strcmp(argv[1],"ext4");
    image=fopen(argv[2],"r+b");
    assert(image);
    fseek(image,0,SEEK_END);
    uint32_t n=ftell(image)/512;
    if (argc==5) {
        first=strtoul(argv[3],NULL,10);
        unsigned length=strtoul(argv[4],NULL,10);
        assert(first<n && length && length<=n-first);
        n=length;
    }
    assert(volume_begin(ext,false,n,image_io));
    assert(vmkdir("/TEST",0700)<0 && errno==EROFS);
    assert(volume_end() && !writes);
    assert(volume_begin(ext,true,n,image_io));
    assert(vmkdir("/TEST",0700)==0);
    int fd=vopen("/TEST/log",O_CREAT|O_EXCL|O_WRONLY,0600);
    assert(fd>=0);
    unsigned char data[10293],copy[sizeof(data)];
    for (unsigned i=0;i<sizeof(data);++i) data[i]=i*17;
    assert(vwrite(fd,data,sizeof(data))==sizeof(data));
    assert(!vsync(fd) && !vclose(fd));
    assert(vopen("/TEST/log",O_CREAT|O_EXCL|O_WRONLY,0600)<0 && errno==EEXIST);
    assert(vrename("/TEST/log","/TEST/read.bin")==0);
    assert(vrmdir("/TEST")<0);
    uint64_t total,available;
    assert(volume_stats(&total,&available) && available<total);
    assert(volume_end());
    assert(volume_begin(ext,false,n,image_io));
    DIR* dir=vopendir("/TEST");
    assert(dir);
    struct dirent* entry;
    int seen=0;
    while ((entry=vnext(dir))) if (!strcmp(entry->d_name,"read.bin")) ++seen;
    assert(seen==1 && !vend(dir));
    fd=vopen("/TEST/read.bin",O_RDONLY,0);
    assert(fd>=0 && vseek(fd,500,SEEK_SET)==500);
    assert(vread(fd,copy,101)==101 && !memcmp(data+500,copy,101));
    assert(vseek(fd,0,SEEK_SET)==0 && vread(fd,copy,sizeof(copy))==sizeof(data));
    assert(!memcmp(data,copy,sizeof(data)) && !vclose(fd));
    assert(volume_end());
    assert(volume_begin(ext,true,n,image_io));
    assert(!vremove("/TEST/read.bin") && !vrmdir("/TEST"));
    assert(volume_end() && writes);
    assert(!fclose(image));
    puts("PASS read-only, create, sync, rename, remount, list, read, remove");
}
