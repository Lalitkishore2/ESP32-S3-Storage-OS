#include "../../src/filesystems/nt_volume.c"
#include <assert.h>
#include <stdio.h>

static FILE *image;
static uint32_t blocks;
static unsigned writes;
static bool disk(bool wr,void *buf,uint32_t at,uint32_t n) {
    assert(n==1 && at<blocks);
    assert(!fseek(image,(long)at*512,SEEK_SET));
    if (!wr) return fread(buf,512,n,image)==n;
    ++writes;
    return fwrite(buf,512,n,image)==n;
}
int main(int argc,char **argv) {
    assert(argc>=2);
    image=fopen(argv[1],"r+b");
    assert(image && !fseek(image,0,SEEK_END));
    blocks=ftell(image)/512-1;
    if (argc==3) {
        assert(!nt_volume_begin(blocks,disk) && !writes);
        fclose(image);
        return 0;
    }
    assert(nt_volume_begin(blocks,disk));
    assert(!writes);
    struct stat st;
    assert(n_stat("/$MFT",&st)<0);
    assert(!n_mkdir("/STGHUB",0700));
    assert(!n_mkdir("/Demo",0700));
    assert(n_mkdir("/demo",0700)<0 && errno==EEXIST);
    int fd=n_open("/STGHUB/stage.tmp",O_CREAT|O_WRONLY|O_EXCL,0600);
    assert(fd>=0);
    unsigned char buf[65539],out[65539];
    for (unsigned j=0;j<sizeof(buf);j++) buf[j]=j*37;
    assert(n_write(fd,buf,37)==37);
    assert(n_write(fd,buf+37,sizeof(buf)-37)==sizeof(buf)-37);
    assert(!n_sync(fd) && !n_close(fd));
    assert(!n_rename("/STGHUB/stage.tmp","/Demo/First.bin"));
    assert(!n_stat("/Demo/First.bin",&st) && st.st_size==sizeof(buf));
    assert(!n_rename("/Demo/First.bin","/Normal File.bin"));
    assert(!n_rmdir("/Demo"));
    assert(nt_volume_end() && writes);
    assert(nt_volume_begin(blocks,disk));
    DIR *d=n_opendir("/");
    assert(d);
    bool found=false;
    for(struct dirent *p;(p=n_readdir(d));) found |= !strcmp(p->d_name,"Normal File.bin");
    assert(found && !n_closedir(d));
    fd=n_open("/Normal File.bin",O_RDONLY,0);
    assert(fd>=0 && n_read(fd,out,sizeof(out))==sizeof(out) && !memcmp(out,buf,sizeof(buf)));
    assert(n_seek(fd,7,SEEK_SET)==7 && n_read(fd,out,6)==6 && !memcmp(out,buf+7,6));
    assert(!n_close(fd));
    assert(!n_unlink("/Normal File.bin"));
    assert(!n_rmdir("/STGHUB"));
    assert(nt_volume_end());
    fclose(image);
    puts("PASS direct NTFS operations and remount");
}
