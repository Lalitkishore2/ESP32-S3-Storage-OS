// Single mounted USB partition, serialized by UsbStorageLock.
#include "ntfs3g/config.h"
#include <dirent.h>
#include "ntfs3g/device.h"
#include "ntfs3g/volume.h"
#include "ntfs3g/inode.h"
#include "ntfs3g/attrib.h"
#include "ntfs3g/dir.h"
#include "ntfs3g/unistr.h"
#include "ntfs3g/misc.h"
#include "ntfs3g/logging.h"
#include "nt_volume.h"
#ifdef ESP_PLATFORM
#include "esp_vfs.h"
#endif

static ntfs_volume *vol;
static volume_io sectors;
static s64 limit, cursor;
static bool enabled, fault;
static unsigned char scratch[512] __attribute__((aligned(4)));

static int bad(int e) { errno=e; return -1; }
static int dev_open(struct ntfs_device *d,int flags) {
    if ((flags&O_ACCMODE)!=O_RDWR) return bad(EROFS);
    NDevSetOpen(d);
    NDevSetBlock(d);
    cursor=0;
    return 0;
}
static int dev_sync(struct ntfs_device *d) {
    if (fault) return bad(EIO);
    NDevClearDirty(d);
    return 0;
}
static int dev_close(struct ntfs_device *d) {
    NDevClearOpen(d);
    return dev_sync(d);
}
static s64 dev_seek(struct ntfs_device *d,s64 delta,int whence) {
    s64 base=whence==SEEK_SET ? 0 : whence==SEEK_CUR ? cursor : whence==SEEK_END ? limit : -1;
    if (base<0 || delta < -base || delta>limit-base) return bad(EINVAL);
    return cursor=base+delta;
}
static s64 bytes_io(bool write,void *buf,s64 len,s64 pos) {
    if (fault) return bad(EIO);
    if (write && !enabled) return bad(EROFS);
    if (pos<0 || len<0 || pos>limit || len>limit-pos || len>SIZE_MAX) return bad(EINVAL);
    unsigned char *p=buf;
    s64 left=len;
    while (left) {
        unsigned off=pos%512, take=512-off;
        if (left<take) take=left;
        uint32_t block=pos/512;
        if ((!write || take!=512) && !sectors(false,scratch,block,1)) goto failure;
        if (write) {
            memcpy(scratch+off,p,take);
            if (!sectors(true,scratch,block,1)) goto failure;
        } else memcpy(p,scratch+off,take);
        p+=take;
        pos+=take;
        left-=take;
    }
    return len;
failure:
    fault=true;
    return bad(EIO);
}
static s64 dev_pread(struct ntfs_device *d,void *b,s64 n,s64 pos) { return bytes_io(false,b,n,pos); }
static s64 dev_pwrite(struct ntfs_device *d,const void *b,s64 n,s64 pos) { return bytes_io(true,(void*)b,n,pos); }
static s64 dev_read(struct ntfs_device *d,void *b,s64 n) {
    s64 r=dev_pread(d,b,n,cursor);
    if (r>0) cursor+=r;
    return r;
}
static s64 dev_write(struct ntfs_device *d,const void *b,s64 n) {
    s64 r=dev_pwrite(d,b,n,cursor);
    if (r>0) cursor+=r;
    return r;
}
static int dev_stat(struct ntfs_device *d,struct stat *s) {
    memset(s,0,sizeof(*s));
    s->st_mode=S_IFBLK;
    return 0;
}
static int dev_ioctl(struct ntfs_device *d,unsigned long cmd,void *arg) { return bad(ENOTTY); }
static struct ntfs_device_operations ops={
    dev_open,dev_close,dev_seek,dev_read,dev_write,dev_pread,dev_pwrite,dev_sync,dev_stat,dev_ioctl
};

static bool directory(ntfs_inode *i) { return (i->mrec->flags & MFT_RECORD_IS_DIRECTORY)!=0; }
static bool allowed(ntfs_inode *i) {
    return i && (i->mft_no==FILE_root || (i->mft_no>=16 &&
        !(i->flags & (FILE_ATTR_SYSTEM|FILE_ATTR_HIDDEN|FILE_ATTR_REPARSE_POINT|
                      FILE_ATTR_ENCRYPTED|FILE_ATTR_SPARSE_FILE|FILE_ATTR_COMPRESSED))));
}
static ntfs_inode *lookup(const char *path) {
    if (!path || *path!='/' || !vol || fault) { errno=EINVAL; return NULL; }
    ntfs_inode *i=ntfs_inode_open(vol,FILE_root);
    while (*path=='/') path++;
    while (i && *path) {
        const char *end=strchr(path,'/');
        size_t n=end?(size_t)(end-path):strlen(path);
        char part[256];
        if (!n || n>=sizeof(part) || *path=='$' || !directory(i)) {
            ntfs_inode_close(i); errno=EACCES; return NULL;
        }
        memcpy(part,path,n);part[n]=0;
        if (!strcmp(part,".") || !strcmp(part,"..") || strpbrk(part,":\\")) {
            ntfs_inode_close(i); errno=EACCES; return NULL;
        }
        u64 ref=ntfs_inode_lookup_by_mbsname(i,part);
        int error=errno;
        if (ntfs_inode_close(i)) return NULL;
        if (ref==(u64)-1) { errno=error; return NULL; }
        i=ntfs_inode_open(vol,ref);
        if (i && !allowed(i)) {
            ntfs_inode_close(i); errno=EACCES; return NULL;
        }
        if (!end) break;
        path=end+1;
    }
    return i;
}
typedef struct { ntfs_inode *dir; ntfschar *name; int len; } Parent;
static void release(Parent *p) {
    int e=errno;
    ntfs_free(p->name);
    if (p->dir && ntfs_inode_close(p->dir)) fault=true;
    errno=e;
}
static int parent(const char *path,Parent *p,bool creating) {
    const char *slash=strrchr(path,'/');
    if (!slash || !slash[1] || slash[1]=='$' || strlen(path)>279) return bad(EINVAL);
    char dir[280];
    size_t n=slash==path ? 1 : (size_t)(slash-path);
    memcpy(dir,path,n);dir[n]=0;
    p->dir=lookup(dir);
    if (!p->dir) return -1;
    p->len=ntfs_mbstoucs(slash+1,&p->name);
    if (!directory(p->dir) || (p->dir->flags&FILE_ATTR_READONLY && p->dir->mft_no!=FILE_root) ||
        p->len<1 || p->len>255 || ntfs_forbidden_chars(p->name,p->len,TRUE) ||
        ntfs_forbidden_names(vol,p->name,p->len,TRUE)) {
        release(p);return bad(EACCES);
    }
    if (creating) {
        u64 ref=ntfs_inode_lookup_by_name(p->dir,p->name,p->len);
        if (ref!=(u64)-1 || errno!=ENOENT) {
            release(p);return bad(ref!=(u64)-1?EEXIST:EIO);
        }
    }
    return 0;
}
static ntfs_inode *create_node(const char *path,mode_t type) {
    Parent p={0};
    if (parent(path,&p,true)) return NULL;
    ntfs_inode *i=ntfs_create(p.dir,0,p.name,p.len,type);
    release(&p);
    return i;
}
static int n_mkdir(const char *path,mode_t mode) {
    ntfs_inode *i=create_node(path,S_IFDIR);
    return i ? ntfs_inode_close(i) : -1;
}
static int n_stat(const char *path,struct stat *st) {
    ntfs_inode *i=lookup(path);
    if (!i) return -1;
    memset(st,0,sizeof(*st));
    st->st_mode=directory(i)?S_IFDIR|0755:S_IFREG|0644;
    if (!directory(i)) st->st_size=i->data_size;
    bool overflow=!directory(i) && st->st_size!=i->data_size;
    if (ntfs_inode_close(i)) return -1;
    return overflow?bad(EOVERFLOW):0;
}
static int remove_node(const char *path,bool dir) {
    ntfs_inode *i=lookup(path);
    if (!i) return -1;
    if (i->mft_no<16 || (i->flags&FILE_ATTR_READONLY) || directory(i)!=dir ||
        (dir && ntfs_check_empty_dir(i))) {
        ntfs_inode_close(i);return bad(EACCES);
    }
    Parent p={0};
    if (parent(path,&p,false)) {ntfs_inode_close(i);return -1;}
    // ntfs_delete consumes both inodes, even on failure.
    int rc=ntfs_delete(vol,path,i,p.dir,p.name,p.len);
    ntfs_free(p.name);
    return rc;
}
static int n_unlink(const char *path) {return remove_node(path,false);}
static int n_rmdir(const char *path) {return remove_node(path,true);}
static int n_rename(const char *from,const char *to) {
    ntfs_inode *i=lookup(from);
    if (!i) return -1;
    // Only file moves. Never create hard links to directories.
    if (directory(i) || (i->flags&FILE_ATTR_READONLY)) {
        ntfs_inode_close(i);return bad(EACCES);
    }
    Parent p={0};
    if (parent(to,&p,true)) {ntfs_inode_close(i);return -1;}
    int rc=ntfs_link(i,p.dir,p.name,p.len);
    release(&p);
    if (ntfs_inode_close(i) || rc || fault) return -1;
    // Prefer two valid links over data loss on a partial rename.
    return n_unlink(from);
}

typedef struct { ntfs_inode *i; ntfs_attr *a; s64 pos; bool writing; } File;
static File files[6];
static int n_open(const char *path,int flags,int mode) {
    int fd=0;
    while (fd<6 && files[fd].i) fd++;
    if (fd==6) return bad(EMFILE);
    bool writing=(flags&O_ACCMODE)!=O_RDONLY;
    if (writing && ((flags&(O_CREAT|O_EXCL))!=(O_CREAT|O_EXCL))) return bad(EACCES);
    ntfs_inode *i=writing?create_node(path,S_IFREG):lookup(path);
    if (!i) return -1;
    ntfs_attr *a=directory(i)?NULL:ntfs_attr_open(i,AT_DATA,AT_UNNAMED,0);
    if (!a) {ntfs_inode_close(i);return bad(EIO);}
    files[fd]=(File){i,a,0,writing};
    return fd;
}
static ssize_t n_read(int fd,void *b,size_t len) {
    File *f=files+fd;
    s64 n=ntfs_attr_pread(f->a,f->pos,len,b);
    if (n>0) f->pos+=n;
    return n;
}
static ssize_t n_write(int fd,const void *b,size_t len) {
    File *f=files+fd;
    if (!f->writing) return bad(EBADF);
    s64 n=ntfs_attr_pwrite(f->a,f->pos,len,b);
    if (n>0) f->pos+=n;
    return n;
}
static off_t n_seek(int fd,off_t off,int whence) {
    File *f=files+fd;
    s64 base=whence==SEEK_SET?0:whence==SEEK_CUR?f->pos:whence==SEEK_END?f->a->data_size:-1;
    if (base<0 || off < -base || off>f->a->data_size-base) return bad(EINVAL);
    if ((off_t)(base+off)!=base+off) return bad(EOVERFLOW);
    return f->pos=base+off;
}
static int n_sync(int fd) {return ntfs_inode_sync(files[fd].i);}
static int n_close(int fd) {
    File f=files[fd];
    files[fd]=(File){0};
    if (f.writing) ntfs_inode_update_times(f.i,NTFS_UPDATE_MCTIME);
    ntfs_attr_close(f.a);
    return ntfs_inode_close(f.i);
}

typedef struct {
#ifdef ESP_PLATFORM
    DIR base;
#endif
    struct dirent entry;
    unsigned count,at;
    char *names[257];
} List;
static int fill(void *arg,const ntfschar *name,int len,int type,s64 pos,MFT_REF ref,unsigned kind) {
    List *l=arg;
    if (MREF(ref)<16 || type==FILE_NAME_DOS || kind==NTFS_DT_REPARSE || !len || name[0]=='$') return 0;
    if (l->count>=257) {errno=EOVERFLOW;return -1;}
    char *s=NULL;
    int n=ntfs_ucstombs(name,len,&s,0);
    if (n<0) return -1;
    if (n>=sizeof(l->entry.d_name)) {ntfs_free(s);errno=ENAMETOOLONG;return -1;}
    ntfs_inode *i=ntfs_inode_open(vol,ref);
    if (!i) {ntfs_free(s);return -1;}
    if (allowed(i)) l->names[l->count++]=s;
    else ntfs_free(s);
    return ntfs_inode_close(i);
}
static int n_closedir(DIR *d) {
    List *l=(List*)d;
    for (unsigned j=0;j<l->count;j++) ntfs_free(l->names[j]);
    free(l);
    return 0;
}
static DIR *n_opendir(const char *path) {
    ntfs_inode *i=lookup(path);
    if (!i) return NULL;
    List *l=calloc(1,sizeof(List));
    s64 pos=0;
    // Lookup follows Windows case folding, but display the stored spelling.
    NVolSetCaseSensitive(vol);
    int rc=l?ntfs_readdir(i,&pos,l,fill):-1;
    NVolClearCaseSensitive(vol);
    if (ntfs_inode_close(i) || rc) {
        if (l) n_closedir((DIR*)l);
        return NULL;
    }
    return (DIR*)l;
}
static struct dirent *n_readdir(DIR *d) {
    List *l=(List*)d;
    if (l->at==l->count) {errno=0;return NULL;}
    strcpy(l->entry.d_name,l->names[l->at++]);
    return &l->entry;
}

bool nt_volume_begin(uint32_t count,volume_io io) {
    if (vol || !count || !io) return false;
    sectors=io;
    limit=(s64)count*512;
    fault=enabled=false;
    ntfs_set_char_encoding(NULL);
#ifdef ESP_PLATFORM
    ntfs_log_set_handler(ntfs_log_handler_stdout);
#endif
    struct ntfs_device *d=ntfs_device_alloc("usb",0,&ops,NULL);
    if (!d) return false;
    // Never recover a log or ignore hibernation. The device callbacks also
    // prohibit repairs and writes until the mount checks are complete.
    vol=ntfs_device_mount(d,NTFS_MNT_NONE);
    if (!vol) {
        printf("[NTFS] Mount failed errno=%d io=%d\n",errno,fault);
        ntfs_device_free(d);
        return false;
    }
    if (fault || NVolReadOnly(vol) || vol->major_ver!=3 || vol->minor_ver!=1 ||
        (le16_to_cpu(vol->flags)&~0x80u) || vol->sector_size!=512 ||
        vol->cluster_size!=4096 || ntfs_set_ignore_case(vol)) goto fail;
    NVolClearCompression(vol);
#ifdef ESP_PLATFORM
    const esp_vfs_t vfs={
        .flags=ESP_VFS_FLAG_DEFAULT,.open=n_open,.close=n_close,.read=n_read,.write=n_write,
        .fsync=n_sync,.lseek=n_seek,.stat=n_stat,.opendir=n_opendir,.readdir=n_readdir,
        .closedir=n_closedir,.mkdir=n_mkdir,.unlink=n_unlink,.rmdir=n_rmdir,.rename=n_rename
    };
    if (esp_vfs_register("/usb",&vfs,NULL)!=ESP_OK) goto fail;
#endif
    enabled=true;
    return true;
fail:
    printf("[NTFS] Rejected flags=%x cluster=%lu errno=%d\n",
           (unsigned)le16_to_cpu(vol->flags),(unsigned long)vol->cluster_size,errno);
    ntfs_umount(vol,FALSE);
    vol=NULL;
    return false;
}
bool nt_volume_end(void) {
    if (!vol) return true;
    bool ok=true;
    for (int i=0;i<6;i++) if (files[i].i && n_close(i)) ok=false;
#ifdef ESP_PLATFORM
    if (esp_vfs_unregister("/usb")!=ESP_OK) ok=false;
#endif
    if (ntfs_umount(vol,FALSE)) ok=false;
    vol=NULL;
    enabled=false;
    return ok && !fault;
}
