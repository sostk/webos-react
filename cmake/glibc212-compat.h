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
