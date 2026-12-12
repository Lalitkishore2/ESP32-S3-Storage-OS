// The storage lifecycle lock serializes this single-volume VFS.
#include "volume.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <string.h>
#ifdef ESP_PLATFORM
#include "esp_vfs.h"
#ifdef HUB_IMAGE_TEST
#define VOLUME_ROOT "/img"
#else
#define VOLUME_ROOT "/usb"
#endif
#endif
#include <ext4.h>
#include "ex/ff.h"
#include "ex/diskio.h"
#undef DIR

static bool is_ext, writable, active;
static uint32_t blocks;
static volume_io transfer;
static FATFS fat;
static int fail(int code) { errno = code; return -1; }

static int io(bool write, void* data, uint64_t at, uint32_t n) {
    if (!n || at >= blocks || n > blocks-at) return EIO;
    if (write && !writable) return EROFS;
    return transfer(write, data, at, n) ? 0 : EIO;
}
DSTATUS disk_initialize(BYTE p) { return p ? STA_NOINIT : 0; }
DSTATUS disk_status(BYTE p) { return disk_initialize(p); }
DRESULT disk_read(BYTE p, BYTE* b, LBA_t at, UINT n) {
    return p || io(false,b,at,n) ? RES_ERROR : RES_OK;
}
DRESULT disk_write(BYTE p, const BYTE* b, LBA_t at, UINT n) {
    return p || io(true,(void*)b,at,n) ? RES_ERROR : RES_OK;
}
DRESULT disk_ioctl(BYTE p, BYTE cmd, void* b) {
    if (p) return RES_PARERR;
    if (cmd==GET_SECTOR_COUNT) *(LBA_t*)b=blocks;
    else if (cmd==GET_BLOCK_SIZE) *(DWORD*)b=1;
    else if (cmd!=CTRL_SYNC) return RES_PARERR;
    return RES_OK;
}
static int noop(struct ext4_blockdev* d) { (void)d; return 0; }
static int bread(struct ext4_blockdev* d, void* b, uint64_t at, uint32_t n) {
    (void)d;
    return io(false,b,at,n);
}
static int bwrite(struct ext4_blockdev* d, const void* b, uint64_t at, uint32_t n) {
    (void)d;
    return io(true,(void*)b,at,n);
}
EXT4_BLOCKDEV_STATIC_INSTANCE(device,512,0,noop,bread,bwrite,noop,NULL,NULL);

static int faterr(FRESULT r) {
    switch (r) {
        case FR_OK: return 0;
        case FR_EXIST: return EEXIST;
        case FR_NO_FILE: case FR_NO_PATH: return ENOENT;
        case FR_DENIED: return EACCES;
        case FR_WRITE_PROTECTED: return EROFS;
        default: return EIO;
    }
}
typedef union { FIL ex; ext4_file ext; } Handle;
static Handle* files[8];

static int vstat(const char* path, struct stat* st) {
    memset(st,0,sizeof(*st));
    uint64_t size=0;
    if (!strcmp(path,"/")) st->st_mode=S_IFDIR;
    else if (is_ext) {
        uint32_t mode;
        int rc=ext4_mode_get(path,&mode);
        if (rc) return fail(rc);
        st->st_mode=mode;
        if (S_ISREG(mode)) {
            ext4_file file;
            rc=ext4_fopen(&file,path,"r");
            if (rc) return fail(rc);
            size=ext4_fsize(&file);
            ext4_fclose(&file);
        }
    } else {
        FILINFO info;
        int rc=faterr(f_stat(path,&info));
        if (rc) return fail(rc);
        st->st_mode=(info.fattrib & AM_DIR) ? S_IFDIR : S_IFREG;
        size=info.fsize;
    }
    if (size>INT32_MAX) return fail(EOVERFLOW);
    st->st_size=size;
    return 0;
}
static int vopen(const char* path,int flags,int mode) {
    (void)mode;
    bool write=(flags&O_ACCMODE)!=O_RDONLY;
    if (write && !writable) return fail(EROFS);
    struct stat st;
    if (!vstat(path,&st)) {
        if (!S_ISREG(st.st_mode)) return fail(EACCES);
        if (flags&O_EXCL) return fail(EEXIST);
    } else if (errno!=ENOENT || !(flags&O_CREAT)) return -1;
    if (write && (!(flags&O_CREAT) || !(flags&(O_TRUNC|O_EXCL)))) return fail(EINVAL);
    int fd=0;
    while (fd<8 && files[fd]) ++fd;
    if (fd==8) return fail(EMFILE);
    Handle* h=calloc(1,sizeof(*h));
    if (!h) return fail(ENOMEM);
    int rc=is_ext ? ext4_fopen(&h->ext,path,write?"w":"r") :
        faterr(f_open(&h->ex,path,write ? FA_WRITE | ((flags&O_EXCL)?FA_CREATE_NEW:FA_CREATE_ALWAYS) : FA_READ));
    if (rc) { free(h); return fail(rc); }
    files[fd]=h;
    return fd;
}
static ssize_t vread(int fd,void* b,size_t n) {
    Handle* h=files[fd];
    if (is_ext) {
        size_t done=0;
        int rc=ext4_fread(&h->ext,b,n,&done);
        if (rc) return fail(rc);
        return done;
    }
    UINT done=0;
    int rc=faterr(f_read(&h->ex,b,n,&done));
    if (rc) return fail(rc);
    return done;
}
static ssize_t vwrite(int fd,const void* b,size_t n) {
    if (!writable) return fail(EROFS);
    Handle* h=files[fd];
    if (is_ext) {
        size_t done=0;
        int rc=ext4_fwrite(&h->ext,b,n,&done);
        if (rc) return fail(rc);
        return done;
    }
    UINT done=0;
    int rc=faterr(f_write(&h->ex,b,n,&done));
    if (rc) return fail(rc);
    return done;
}
static off_t vseek(int fd, off_t off,int origin) {
    Handle* h=files[fd];
    int64_t pos=off;
    if (origin==SEEK_END) pos+=is_ext ? ext4_fsize(&h->ext) : f_size(&h->ex);
    else if (origin==SEEK_CUR) pos+=is_ext ? ext4_ftell(&h->ext) : f_tell(&h->ex);
    else if (origin!=SEEK_SET) return fail(EINVAL);
    if (pos<0 || pos>INT32_MAX) return fail(EINVAL);
    int rc=is_ext ? ext4_fseek(&h->ext,pos,SEEK_SET) : faterr(f_lseek(&h->ex,pos));
    if (rc) return fail(rc);
    return pos;
}
static int vsync(int fd) {
    int rc=is_ext ? ext4_cache_flush("/") : faterr(f_sync(&files[fd]->ex));
    return rc ? fail(rc) : 0;
}
static int vclose(int fd) {
    Handle* h=files[fd];
    int rc=is_ext ? ext4_fclose(&h->ext) : faterr(f_close(&h->ex));
    free(h);
    files[fd]=NULL;
    return rc ? fail(rc) : 0;
}

typedef struct {
#ifdef ESP_PLATFORM
    DIR base;
#endif
    struct dirent entry;
    union { hub_DIR ex; ext4_dir ext; } u;
} Listing;
static DIR* vopendir(const char* path) {
    Listing* l=calloc(1,sizeof(*l));
    if (!l) { errno=ENOMEM; return NULL; }
    int rc=is_ext ? ext4_dir_open(&l->u.ext,path) : faterr(f_opendir(&l->u.ex,path));
    if (rc) { free(l); errno=rc; return NULL; }
    return (DIR*)l;
}
static struct dirent* vnext(DIR* handle) {
    Listing* l=(Listing*)handle;
    errno=0;
    if (is_ext) {
        const ext4_direntry* e=ext4_dir_entry_next(&l->u.ext);
        if (!e) return NULL;
        memcpy(l->entry.d_name,e->name,e->name_length);
        l->entry.d_name[e->name_length]=0;
    } else {
        FILINFO info;
        int rc=faterr(f_readdir(&l->u.ex,&info));
        if (rc || !info.fname[0]) { errno=rc; return NULL; }
        strcpy(l->entry.d_name,info.fname);
    }
    return &l->entry;
}
static int vend(DIR* handle) {
    Listing* l=(Listing*)handle;
    int rc=is_ext ? ext4_dir_close(&l->u.ext) : faterr(f_closedir(&l->u.ex));
    free(l);
    return rc ? fail(rc) : 0;
}
static int vmkdir(const char* path,mode_t mode) {
    (void)mode;
    if (!writable) return fail(EROFS);
    struct stat st;
    if (!vstat(path,&st)) return fail(EEXIST);
    if (errno!=ENOENT) return -1;
    int rc=is_ext ? ext4_dir_mk(path) : faterr(f_mkdir(path));
    return rc ? fail(rc) : 0;
}
static int vremove(const char* path) {
    if (!writable) return fail(EROFS);
    int rc=is_ext ? ext4_fremove(path) : faterr(f_unlink(path));
    return rc ? fail(rc) : 0;
}
static int vrmdir(const char* path) {
    if (!writable || !strcmp(path,"/")) return fail(EACCES);
    // lwext4's dir_rm recursively removes contents. Never invoke it on
    // nonempty directories. The web service handles recursion separately.
    DIR* d=vopendir(path);
    if (!d) return -1;
    struct dirent* e;
    while ((e=vnext(d))) {
        if (strcmp(e->d_name,".") && strcmp(e->d_name,"..")) {
            vend(d);
            return fail(ENOTEMPTY);
        }
    }
    int err=errno;
    if (vend(d) || err) return fail(EIO);
    int rc=is_ext ? ext4_dir_rm(path) : faterr(f_unlink(path));
    return rc ? fail(rc) : 0;
}
static int vrename(const char* from,const char* to) {
    if (!writable) return fail(EROFS);
    struct stat st;
    if (!vstat(to,&st)) return fail(EEXIST);
    if (errno!=ENOENT || vstat(from,&st)) return -1;
    int rc=is_ext ? (S_ISDIR(st.st_mode) ? ext4_dir_mv(from,to) : ext4_frename(from,to)) :
        faterr(f_rename(from,to));
    return rc ? fail(rc) : 0;
}

bool volume_stats(uint64_t* total,uint64_t* available) {
    if (!active) return false;
    if (is_ext) {
        struct ext4_mount_stats s;
        if (ext4_mount_point_stats("/",&s)) return false;
        *total=s.blocks_count*s.block_size;
        *available=s.free_blocks_count*s.block_size;
    } else {
        DWORD count;
        FATFS* f;
        if (f_getfree("",&count,&f)!=FR_OK) return false;
        *total=(uint64_t)(f->n_fatent-2)*f->csize*512;
        *available=(uint64_t)count*f->csize*512;
    }
    return true;
}
bool volume_end(void) {
    if (!active) return true;
    bool ok=true;
    if (is_ext) {
        if (ext4_cache_flush("/")) ok=false;
        if (ext4_umount("/")) ok=false;
        ext4_device_unregister("usb");
    } else if (f_mount(NULL,"",0)!=FR_OK) ok=false;
#ifdef ESP_PLATFORM
    if (esp_vfs_unregister(VOLUME_ROOT)!=ESP_OK) ok=false;
#endif
    active=writable=false;
    return ok;
}
bool volume_begin(bool ext,bool rw,uint32_t sectors,volume_io fn) {
    if (active || !fn || !sectors) return false;
    is_ext=ext;
    writable=rw;
    transfer=fn;
    blocks=sectors;
    if (ext) {
        device.part_size=(uint64_t)sectors*512;
        device.bdif->ph_bcnt=sectors;
        if (ext4_device_register(&device,"usb")) return false;
        if (ext4_mount("usb","/",!rw)) {
            ext4_device_unregister("usb");
            return false;
        }
    } else if (f_mount(&fat,"",1)!=FR_OK || fat.fs_type!=FS_EXFAT || fat.volbase) {
        f_mount(NULL,"",0);
        return false;
    }
#ifdef ESP_PLATFORM
    const esp_vfs_t ops={
        .flags=ESP_VFS_FLAG_DEFAULT,.open=vopen,.close=vclose,.read=vread,.write=vwrite,
        .fsync=vsync,.lseek=vseek,.stat=vstat,.opendir=vopendir,.readdir=vnext,
        .closedir=vend,.mkdir=vmkdir,.unlink=vremove,.rmdir=vrmdir,.rename=vrename
    };
    if (esp_vfs_register(VOLUME_ROOT,&ops,NULL)!=ESP_OK) {
        if (ext) { ext4_umount("/"); ext4_device_unregister("usb"); }
        else f_mount(NULL,"",0);
        return false;
    }
#endif
    active=true;
    return true;
}
