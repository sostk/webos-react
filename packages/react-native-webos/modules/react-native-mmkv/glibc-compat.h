// MMKV's core uses explicit_bzero (glibc 2.25); the runtime's sysroot is glibc 2.12 (webOS 1).
// The same: memset that the compiler may not drop.
#pragma once
#include <string.h>
static inline void rnw_explicit_bzero(void* p, size_t n) {
  memset(p, 0, n);
  __asm__ __volatile__("" : : "r"(p) : "memory");
}
#define explicit_bzero rnw_explicit_bzero
