#include "CrashReport.h"
#include <folly/json.h>
#include <execinfo.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <exception>
#include <fstream>
#include <sstream>

namespace rnwebos {

namespace {

char g_crashPath[512];
char g_logPath[512];
std::string g_previous = "null";
alignas(16) char g_altStack[64 * 1024]; // a stack overflow leaves no stack to run the handler on

// async-signal-safe output: write(2) only, no allocation, no stdio
void put(int fd, const char* s) { if (s) (void)!write(fd, s, std::strlen(s)); }
void putNum(int fd, unsigned long long v, int base = 10) {
  char buf[32];
  int i = sizeof buf;
  buf[--i] = 0;
  do { buf[--i] = "0123456789abcdef"[v % base]; v /= base; } while (v && i > 0);
  put(fd, buf + i);
}

const char* signalName(int sig) {
  switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS: return "SIGBUS";
    case SIGILL: return "SIGILL";
    case SIGFPE: return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default: return "signal";
  }
}

void onFatalSignal(int sig, siginfo_t* info, void*) {
  int fd = open(g_crashPath, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd >= 0) {
    put(fd, "signal="); putNum(fd, sig); put(fd, " "); put(fd, signalName(sig));
    put(fd, "\naddress=0x"); putNum(fd, info ? reinterpret_cast<uintptr_t>(info->si_addr) : 0, 16);
    put(fd, "\ntime="); putNum(fd, static_cast<unsigned long long>(time(nullptr)));
    put(fd, "\npid="); putNum(fd, static_cast<unsigned long long>(getpid()));
    put(fd, "\n--- backtrace ---\n");
    void* frames[64];
    int n = backtrace(frames, 64);
    backtrace_symbols_fd(frames, n, fd);
    if (g_logPath[0]) { // the log's tail: what the app was doing
      int log = open(g_logPath, O_RDONLY);
      if (log >= 0) {
        put(fd, "--- log ---\n");
        off_t end = lseek(log, 0, SEEK_END);
        lseek(log, end > 8192 ? end - 8192 : 0, SEEK_SET);
        char buf[1024];
        for (ssize_t r; (r = read(log, buf, sizeof buf)) > 0;) (void)!write(fd, buf, size_t(r));
        close(log);
      }
    }
    close(fd);
  }
  // die as before (SA_RESETHAND restored the default action; the signal is delivered on return)
  raise(sig);
}

void readPrevious() {
  std::ifstream in(g_crashPath);
  if (!in) return;
  folly::dynamic rec = folly::dynamic::object("backtrace", folly::dynamic::array())("log", folly::dynamic::array());
  std::string line;
  int section = 0; // 0 header, 1 backtrace, 2 log
  while (std::getline(in, line)) {
    if (line == "--- backtrace ---") { section = 1; continue; }
    if (line == "--- log ---") { section = 2; continue; }
    if (section == 1) rec["backtrace"].push_back(line);
    else if (section == 2) rec["log"].push_back(line);
    else if (auto eq = line.find('='); eq != std::string::npos) {
      std::string key = line.substr(0, eq), value = line.substr(eq + 1);
      if (key == "signal") {
        auto sp = value.find(' ');
        rec["signal"] = std::atoi(value.c_str());
        rec["name"] = sp == std::string::npos ? "" : value.substr(sp + 1);
      } else if (key == "time") rec["time"] = double(std::atoll(value.c_str())) * 1000;
      else if (key == "pid") rec["pid"] = std::atoi(value.c_str());
      else rec[key] = value;
    }
  }
  if (rec["log"].size() > 0) rec["log"].erase(rec["log"].begin()); // a partial first line
  g_previous = folly::toJson(rec);
  unlink(g_crashPath);
  std::printf("[crash] the last run ended with %s (record in getPreviousCrash())\n",
              rec.getDefault("name", "a signal").asString().c_str());
}

} // namespace

void installCrashHandler(const std::string& appId, const std::string& logPath) {
  std::snprintf(g_crashPath, sizeof g_crashPath, "/tmp/%s.crash", appId.empty() ? "rnwebos" : appId.c_str());
  std::snprintf(g_logPath, sizeof g_logPath, "%s", logPath.c_str());
  readPrevious();
  void* prime[1];
  backtrace(prime, 1); // loads libgcc's unwinder now: not safe to do in the handler

  stack_t ss{};
  ss.ss_sp = g_altStack;
  ss.ss_size = sizeof g_altStack;
  sigaltstack(&ss, nullptr);
  struct sigaction sa{};
  sa.sa_sigaction = onFatalSignal;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
  sigemptyset(&sa.sa_mask);
  for (int sig : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT}) sigaction(sig, &sa, nullptr);

  // an uncaught C++ exception: its message into the log (then abort, caught above)
  std::set_terminate([] {
    if (auto e = std::current_exception()) {
      try { std::rethrow_exception(e); }
      catch (const std::exception& ex) { std::fprintf(stderr, "[crash] uncaught exception: %s\n", ex.what()); }
      catch (...) { std::fprintf(stderr, "[crash] uncaught exception (not a std::exception)\n"); }
    } else {
      std::fprintf(stderr, "[crash] std::terminate called\n");
    }
    std::fflush(stderr);
    std::abort();
  });
}

const std::string& previousCrashJson() { return g_previous; }

} // namespace rnwebos
