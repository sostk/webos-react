#include "CurlApi.h"

#include <dlfcn.h>
#include <link.h>
#include <pthread.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace rnwebos {
namespace {

// OpenSSL < 1.1 is only thread-safe when the application installs locking callbacks, and libcurl
// does not. Older webOS releases (1.x .. 5.x) ship OpenSSL 1.0.x, so concurrent HTTPS requests
// corrupted memory there. Find the libcrypto the TV's curl loaded and install pthread locks if it
// has the 1.0.x callback API (1.1+ turned these into no-op macros, so the symbols are absent).
namespace openssl_locks {
std::vector<pthread_mutex_t>* g_locks = nullptr;
void lockingCallback(int mode, int n, const char*, int) {
  if (!g_locks || n < 0 || size_t(n) >= g_locks->size()) return;
  if (mode & 1 /* CRYPTO_LOCK */) pthread_mutex_lock(&(*g_locks)[size_t(n)]);
  else pthread_mutex_unlock(&(*g_locks)[size_t(n)]);
}
unsigned long idCallback() { return static_cast<unsigned long>(pthread_self()); }

int findCrypto(struct dl_phdr_info* info, size_t, void* out) {
  if (info->dlpi_name && std::strstr(info->dlpi_name, "libcrypto.so")) {
    *static_cast<std::string*>(out) = info->dlpi_name;
    return 1;
  }
  return 0;
}

void install() {
  std::string path;
  dl_iterate_phdr(&findCrypto, &path);
  if (path.empty()) return;
  void* h = dlopen(path.c_str(), RTLD_NOW | RTLD_NOLOAD);
  if (!h) return;
  auto numLocks = reinterpret_cast<int (*)()>(dlsym(h, "CRYPTO_num_locks"));
  auto setLocking = reinterpret_cast<void (*)(void (*)(int, int, const char*, int))>(dlsym(h, "CRYPTO_set_locking_callback"));
  auto getLocking = reinterpret_cast<void* (*)()>(dlsym(h, "CRYPTO_get_locking_callback"));
  auto setId = reinterpret_cast<void (*)(unsigned long (*)())>(dlsym(h, "CRYPTO_set_id_callback"));
  if (!numLocks || !setLocking) return; // OpenSSL 1.1+: thread-safe by itself
  if (getLocking && getLocking()) return; // someone already installed locks
  g_locks = new std::vector<pthread_mutex_t>(size_t(numLocks()));
  for (auto& m : *g_locks) pthread_mutex_init(&m, nullptr);
  if (setId) setId(&idCallback);
  setLocking(&lockingCallback);
  std::fprintf(stderr, "[http] OpenSSL 1.0.x thread locks installed (%s)\n", path.c_str());
}
} // namespace openssl_locks

} // namespace

const CurlApi& CurlApi::get() {
    static CurlApi api = [] {
      CurlApi a;
      void* h = nullptr;
      for (const char* n : {"libcurl.so.4", "libcurl.so.5", "libcurl-gnutls.so.4", "libcurl.so"})
        if ((h = dlopen(n, RTLD_NOW | RTLD_LOCAL))) break;
      if (!h) {
        std::fprintf(stderr, "[http] libcurl not found: networking disabled\n");
        return a;
      }
#define RNW_SYM(field, name) a.field = reinterpret_cast<decltype(a.field)>(dlsym(h, name))
      RNW_SYM(global_init, "curl_global_init");
      RNW_SYM(easy_init, "curl_easy_init");
      RNW_SYM(easy_setopt, "curl_easy_setopt");
      RNW_SYM(easy_perform, "curl_easy_perform");
      RNW_SYM(easy_getinfo, "curl_easy_getinfo");
      RNW_SYM(easy_cleanup, "curl_easy_cleanup");
      RNW_SYM(easy_strerror, "curl_easy_strerror");
      RNW_SYM(easy_reset, "curl_easy_reset");
      RNW_SYM(slist_append, "curl_slist_append");
      RNW_SYM(slist_free_all, "curl_slist_free_all");
      RNW_SYM(share_init, "curl_share_init");
      RNW_SYM(share_setopt, "curl_share_setopt");
#undef RNW_SYM
      a.ok = a.global_init && a.easy_init && a.easy_setopt && a.easy_perform && a.easy_getinfo &&
             a.easy_cleanup && a.easy_strerror && a.slist_append && a.slist_free_all;
      if (a.ok) {
        a.global_init(CURL_GLOBAL_ALL);
        openssl_locks::install();
      }
      return a;
    }();
    return api;
}

} // namespace rnwebos
