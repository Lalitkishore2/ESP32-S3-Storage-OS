#pragma once
#define HAVE_CONFIG_H 1
#define HAVE_CTYPE_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_FFS 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_INTTYPES_H 1
#define HAVE_LIMITS_H 1
#define HAVE_LOCALE_H 1
#define HAVE_MBSINIT 1
#define HAVE_STDARG_H 1
#define HAVE_STDDEF_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDIO_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STRSEP 1
#define HAVE_SYS_PARAM_H 1
#define HAVE_SYS_STAT_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_TIME_H 1
#define HAVE_UNISTD_H 1
#define HAVE_WCHAR_H 1
#define HAVE_REALPATH 1
#define NO_NTFS_DEVICE_DEFAULT_IO_OPS 1
#define __timespec_defined 1
#define VERSION "embedded-bc39e0a"
#define PACKAGE "ntfs-3g"
#include <stdint.h>
#include <sys/types.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/stat.h>
#include <unistd.h>
#include <fcntl.h>

#include <limits.h>
#ifdef __linux__
#define HAVE_LINUX_HDREG_H 1
#define HAVE_SYS_SYSMACROS_H 1
#include <sys/sysmacros.h>
#else
#define major(d) (((d)>>8)&255)
#define minor(d) ((d)&255)
#define makedev(a,b) (((a)<<8)|(b))
#endif
