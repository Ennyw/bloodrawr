// Settings for the archive libraries in this folder.
#pragma once
#if defined(_WIN32)
#include "config_windows.h"
#if !defined(__MINGW32__)
#undef HAVE_UNISTD_H
#undef HAVE_DIRENT_H
#undef HAVE_PTHREAD_H
#undef HAVE_STRINGS_H
#undef HAVE_SYS_CDEFS_H
#undef HAVE_SYS_PARAM_H
#undef HAVE_SYS_TIME_H
#undef HAVE_UTIME_H
#undef HAVE_FSEEKO
#undef HAVE_FTRUNCATE
#undef HAVE_GETTIMEOFDAY
#undef HAVE_MKSTEMP
#undef HAVE_DECL_SSIZE_MAX
#undef HAVE_XMLLITE_H
#undef HAVE_LIBXMLLITE
#ifndef mode_t
#define mode_t unsigned short
#endif
#ifndef pid_t
#define pid_t int
#endif
#ifndef ssize_t
#include <BaseTsd.h>
typedef SSIZE_T ssize_t;
#endif
#endif
#else
#include "config_linux.h"
#endif
#define HAVE_ZLIB_H 1
#define HAVE_LIBZ 1
#define HAVE_BZLIB_H 1
#define HAVE_LIBBZ2 1
#define HAVE_LZMA_H 1
#define HAVE_LIBLZMA 1
#ifndef LZMA_API_STATIC
#define LZMA_API_STATIC 1
#endif
// xz
#undef HAVE_STDBOOL_H
#define HAVE_STDBOOL_H 1
#undef HAVE__BOOL
#define HAVE__BOOL 1
#define TUKLIB_SYMBOL_PREFIX lzma_
#define HAVE_DECODERS 1
#define HAVE_DECODER_LZMA1 1
#define HAVE_DECODER_LZMA2 1
#define HAVE_DECODER_X86 1
#define HAVE_DECODER_ARM 1
#define HAVE_DECODER_ARMTHUMB 1
#define HAVE_DECODER_ARM64 1
#define HAVE_DECODER_POWERPC 1
#define HAVE_DECODER_IA64 1
#define HAVE_DECODER_SPARC 1
#define HAVE_DECODER_RISCV 1
#define HAVE_DECODER_DELTA 1
#define HAVE_CHECK_CRC32 1
#define HAVE_CHECK_CRC64 1
#define HAVE_CHECK_SHA256 1
#define HAVE_LZIP_DECODER 1
#define HAVE_SMALL_NO 1
#define ASSUME_RAM 128
#define PACKAGE_NAME_XZ "XZ Utils"
#ifndef PACKAGE_BUGREPORT
#define PACKAGE_BUGREPORT ""
#endif
#ifndef PACKAGE_URL
#define PACKAGE_URL ""
#endif
#ifndef PACKAGE_NAME
#define PACKAGE_NAME "BloodRawr"
#endif
#ifndef NDEBUG
#define NDEBUG 1
#endif
// Archives with passwords are turned away, so there's nothing to decrypt.
#undef HAVE_BCRYPT_H
