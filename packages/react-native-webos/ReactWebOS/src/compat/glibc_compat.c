/* Functions newer than the glibc 2.12 baseline, implemented in-binary so the executable loads on
 * every webOS release (glibc 2.12+ on the oldest TVs). */
#include <errno.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef __NR_sendmmsg
#define __NR_sendmmsg 374 /* ARM EABI */
#endif

int sendmmsg(int fd, struct mmsghdr* vec, unsigned int vlen, int flags) {
  long r = syscall(__NR_sendmmsg, fd, vec, vlen, flags);
  if (r >= 0 || errno != ENOSYS) return (int)r;
  unsigned int i;
  for (i = 0; i < vlen; i++) { /* kernel < 3.0 */
    ssize_t n = sendmsg(fd, &vec[i].msg_hdr, flags);
    if (n < 0) return i ? (int)i : -1;
    vec[i].msg_len = (unsigned int)n;
  }
  return (int)i;
}
