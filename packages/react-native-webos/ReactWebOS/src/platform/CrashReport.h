// Native crash records. A fatal signal (SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT: an uncaught C++
// exception ends in abort, its what() logged first) writes /tmp/<appId>.crash with the signal, the
// fault address, the time, a backtrace and the last 8 KB of the app's log, then the process dies as
// it would have (the system's own crash handling still runs). The next launch reads the record,
// removes it and hands it to JS (react-native-webos getPreviousCrash()), for the app to report.
// /tmp lasts until the TV reboots: a crash is reported at the next launch before that.
#pragma once
#include <string>

namespace rnwebos {

// Call once, early in main, after the log file is set up (logPath: "" when logging to a terminal).
void installCrashHandler(const std::string& appId, const std::string& logPath);

// The last run's record as JSON: {signal, name, address, time (ms since the epoch), pid,
// backtrace: [lines], log: [lines]}, or "null".
const std::string& previousCrashJson();

} // namespace rnwebos
