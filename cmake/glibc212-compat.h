/* Force-included into every TU built for webOS. The NDK sysroot is glibc 2.12 (so binaries load on
 * every webOS release), but its headers predate constants that modern code uses. Each of these is a
 * kernel ABI value; using it on an older kernel fails at runtime with EINVAL, which callers handle. */
#pragma once
#include <features.h>
#ifdef __linux__
#ifndef MADV_HUGEPAGE
#define MADV_HUGEPAGE 14
#endif
#ifndef MADV_NOHUGEPAGE
#define MADV_NOHUGEPAGE 15
#endif
#ifndef MADV_DONTDUMP
#define MADV_DONTDUMP 16
#endif
#ifndef MADV_DODUMP
#define MADV_DODUMP 17
#endif
#endif

#ifdef __cplusplus
/* Upstream RN is built with clang/libc++, whose headers pull in <cstdint> transitively; libstdc++
 * doesn't, so a handful of RN files use uint8_t etc. without including it. */
#include <cstdint>
#endif

/* sendmmsg() entered glibc in 2.14 (the syscall in Linux 3.0). runtime/src/compat/glibc_compat.c
 * provides it, so the binary needs no GLIBC_2.14 symbol. */
#if defined(__linux__) && !defined(RNW_NO_SENDMMSG_DECL)
#ifdef __cplusplus
extern "C" {
#endif
struct mmsghdr;
int sendmmsg(int fd, struct mmsghdr* vec, unsigned int vlen, int flags);
#ifdef __cplusplus
}
#endif
#endif
