// SQLite for expo-sqlite (modules/SQLiteModule.cpp), from the TV's own libsqlite3.
//
// Every webOS ships SQLite as libsqlite3.so.0, of its own age and build:
//   webOS 1-2: 3.7.15   3-3.5: 3.8.6   4-4.5: 3.14.1   5-6: 3.23.1   (FTS3/4, R*Tree)
//   webOS 22-23: 3.31.1 (+ JSON1, FTS5)   24-25: 3.38.5 (+ math)   26: 3.45.3
// None has the session extension. The runtime is compiled against SQLite's public header
// (third_party/sqlite/sqlite3.h) without linking SQLite: each sqlite3_* function it calls is
// defined here and forwards to the TV's, loaded on first use. A function the TV's SQLite lacks is
// emulated from older API (sqlite3_serialize and sqlite3_deserialize, 3.23+ and not in the TVs'
// builds before webOS 24, through the backup API and a temporary file; sqlite3_errstr,
// sqlite3_close_v2, sqlite3_malloc64), or does without (the subtype functions, 3.9+).
//
// SQL functions newer than the TV's SQLite are added to every connection sqlite3_open_v2 opens:
// JSON1's (json, json_extract, json_set, json_group_array, ...; not json_each or json_tree), the
// math functions, iif, concat, concat_ws, printf and format, unhex, octet_length, string_agg,
// likely, unlikely and likelihood. Which ones the TV lacks is found once, by preparing a call to
// each. SQL syntax can't be added: RETURNING, window functions, the -> and ->> operators, FTS5
// and the like work only where the TV's SQLite has them. The exception is an UPSERT that means the
// same as INSERT OR IGNORE or INSERT OR REPLACE: before 3.24, sqlite3_prepare_v2 prepares it as
// that (rewriteUpsert).
#include "SqliteBridge.h"

#include "sqlite3.h"

#include <dlfcn.h>
#include <unistd.h>

#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <regex>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace rnwebos::sqlite {
namespace {

struct Lib {
  void* handle = nullptr;
  int version = 0;
};

const Lib& lib() {
  static const Lib l = [] {
    Lib r;
    r.handle = dlopen("libsqlite3.so.0", RTLD_NOW | RTLD_LOCAL);
    if (!r.handle) {
      std::fprintf(stderr, "[sqlite] no libsqlite3: %s\n", dlerror());
      return r;
    }
    if (auto number = reinterpret_cast<int (*)()>(dlsym(r.handle, "sqlite3_libversion_number"))) r.version = number();
    std::fprintf(stderr, "[sqlite] SQLite %d.%d.%d\n", r.version / 1000000, r.version / 1000 % 1000, r.version % 1000);
    return r;
  }();
  return l;
}

template <typename F>
F resolve(const char* name) {
  return lib().handle ? reinterpret_cast<F>(dlsym(lib().handle, name)) : nullptr;
}

} // namespace
} // namespace rnwebos::sqlite

using rnwebos::sqlite::resolve;

// <name> forwards to the TV's <name>; `fail` runs when its SQLite has no such function
#define SQLITE_BRIDGE(ret, name, params, args, fail)       \
  extern "C" ret name params {                             \
    static const auto fn = resolve<ret(*) params>(#name);  \
    if (!fn) { fail; }                                     \
    return fn args;                                        \
  }

namespace {
const char* errorString(int code) {
  switch (code & 0xff) {
    case SQLITE_OK: return "not an error";
    case SQLITE_ERROR: return "SQL logic error";
    case SQLITE_INTERNAL: return "internal error";
    case SQLITE_PERM: return "access permission denied";
    case SQLITE_ABORT: return "query aborted";
    case SQLITE_BUSY: return "database is locked";
    case SQLITE_LOCKED: return "database table is locked";
    case SQLITE_NOMEM: return "out of memory";
    case SQLITE_READONLY: return "attempt to write a readonly database";
    case SQLITE_INTERRUPT: return "interrupted";
    case SQLITE_IOERR: return "disk I/O error";
    case SQLITE_CORRUPT: return "database disk image is malformed";
    case SQLITE_NOTFOUND: return "unknown operation";
    case SQLITE_FULL: return "database or disk is full";
    case SQLITE_CANTOPEN: return "unable to open database file";
    case SQLITE_PROTOCOL: return "locking protocol";
    case SQLITE_SCHEMA: return "database schema has changed";
    case SQLITE_TOOBIG: return "string or blob too big";
    case SQLITE_CONSTRAINT: return "constraint failed";
    case SQLITE_MISMATCH: return "datatype mismatch";
    case SQLITE_MISUSE: return "bad parameter or other API misuse";
    case SQLITE_AUTH: return "authorization denied";
    case SQLITE_RANGE: return "column index out of range";
    case SQLITE_NOTADB: return "file is not a database";
    case SQLITE_ROW: return "another row available";
    case SQLITE_DONE: return "no more rows available";
    default: return "unknown error";
  }
}
} // namespace

// --- the library and connections
SQLITE_BRIDGE(const char*, sqlite3_libversion, (void), (), return "0.0.0")
SQLITE_BRIDGE(int, sqlite3_libversion_number, (void), (), return 0)
SQLITE_BRIDGE(int, sqlite3_close, (sqlite3* db), (db), return SQLITE_OK)
SQLITE_BRIDGE(int, sqlite3_close_v2, (sqlite3* db), (db), return sqlite3_close(db))
SQLITE_BRIDGE(const char*, sqlite3_errmsg, (sqlite3* db), (db), return "the TV has no libsqlite3")
SQLITE_BRIDGE(int, sqlite3_errcode, (sqlite3* db), (db), return SQLITE_ERROR)
SQLITE_BRIDGE(const char*, sqlite3_errstr, (int code), (code), return errorString(code))
SQLITE_BRIDGE(void*, sqlite3_malloc, (int size), (size), return nullptr)
SQLITE_BRIDGE(void*, sqlite3_malloc64, (sqlite3_uint64 size), (size),
              return size <= sqlite3_uint64(INT_MAX) ? sqlite3_malloc(int(size)) : nullptr)
SQLITE_BRIDGE(void, sqlite3_free, (void* p), (p), return)
SQLITE_BRIDGE(int, sqlite3_exec,
              (sqlite3* db, const char* sql, int (*callback)(void*, int, char**, char**), void* arg, char** error),
              (db, sql, callback, arg, error), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_get_autocommit, (sqlite3* db), (db), return 1)
SQLITE_BRIDGE(int, sqlite3_threadsafe, (void), (), return 0)
SQLITE_BRIDGE(int, sqlite3_busy_handler, (sqlite3* db, int (*handler)(void*, int), void* context), (db, handler, context), return SQLITE_OK)
SQLITE_BRIDGE(void, sqlite3_interrupt, (sqlite3* db), (db), return)
SQLITE_BRIDGE(sqlite3_int64, sqlite3_last_insert_rowid, (sqlite3* db), (db), return 0)
SQLITE_BRIDGE(int, sqlite3_changes, (sqlite3* db), (db), return 0)
SQLITE_BRIDGE(sqlite3_filename, sqlite3_db_filename, (sqlite3* db, const char* schema), (db, schema), return nullptr)
SQLITE_BRIDGE(void*, sqlite3_update_hook,
              (sqlite3* db, void (*callback)(void*, int, const char*, const char*, sqlite3_int64), void* arg),
              (db, callback, arg), return nullptr)
SQLITE_BRIDGE(int, sqlite3_enable_load_extension, (sqlite3* db, int on), (db, on), return SQLITE_ERROR)
SQLITE_BRIDGE(int, sqlite3_load_extension, (sqlite3* db, const char* file, const char* entry, char** error),
              (db, file, entry, error), return SQLITE_ERROR)

// --- statements
namespace rnwebos::sqlite {
std::string rewriteUpsert(sqlite3* db, const std::string& sql);
}

// before SQLite 3.24 (webOS 1-6), an UPSERT that means the same as INSERT OR IGNORE / INSERT OR
// REPLACE is prepared as that (rewriteUpsert below): expo-sqlite's kv-store and localStorage set
// values with one
extern "C" int sqlite3_prepare_v2(sqlite3* db, const char* sql, int bytes, sqlite3_stmt** stmt, const char** tail) {
  static const auto fn = resolve<int (*)(sqlite3*, const char*, int, sqlite3_stmt**, const char**)>("sqlite3_prepare_v2");
  if (!fn) {
    if (stmt) *stmt = nullptr;
    return SQLITE_MISUSE;
  }
  int rc = fn(db, sql, bytes, stmt, tail);
  if (rc == SQLITE_OK || rnwebos::sqlite::version() >= 3024000 || !sql) return rc;
  std::string source = bytes < 0 ? std::string(sql) : std::string(sql, size_t(bytes));
  std::string rewritten = rnwebos::sqlite::rewriteUpsert(db, source);
  if (rewritten.empty()) {
    fn(db, sql, bytes, stmt, tail); // SQLite's own error again (rewriteUpsert's PRAGMA replaced it)
    return rc;
  }
  sqlite3_stmt* replacement = nullptr;
  if (fn(db, rewritten.c_str(), -1, &replacement, nullptr) != SQLITE_OK) {
    sqlite3_finalize(replacement);
    fn(db, sql, bytes, stmt, tail); // SQLite's own error again
    return rc;
  }
  if (stmt) *stmt = replacement;
  if (tail) *tail = sql + source.size(); // the whole text was the one statement
  return SQLITE_OK;
}
SQLITE_BRIDGE(int, sqlite3_step, (sqlite3_stmt* stmt), (stmt), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_reset, (sqlite3_stmt* stmt), (stmt), return SQLITE_OK)
SQLITE_BRIDGE(int, sqlite3_finalize, (sqlite3_stmt* stmt), (stmt), return SQLITE_OK)
SQLITE_BRIDGE(int, sqlite3_clear_bindings, (sqlite3_stmt* stmt), (stmt), return SQLITE_OK)
SQLITE_BRIDGE(int, sqlite3_bind_parameter_index, (sqlite3_stmt* stmt, const char* name), (stmt, name), return 0)
SQLITE_BRIDGE(int, sqlite3_bind_null, (sqlite3_stmt* stmt, int i), (stmt, i), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_bind_int, (sqlite3_stmt* stmt, int i, int v), (stmt, i, v), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_bind_int64, (sqlite3_stmt* stmt, int i, sqlite3_int64 v), (stmt, i, v), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_bind_double, (sqlite3_stmt* stmt, int i, double v), (stmt, i, v), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_bind_text, (sqlite3_stmt* stmt, int i, const char* v, int n, void (*d)(void*)),
              (stmt, i, v, n, d), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_bind_blob, (sqlite3_stmt* stmt, int i, const void* v, int n, void (*d)(void*)),
              (stmt, i, v, n, d), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_column_count, (sqlite3_stmt* stmt), (stmt), return 0)
SQLITE_BRIDGE(const char*, sqlite3_column_name, (sqlite3_stmt* stmt, int i), (stmt, i), return nullptr)
SQLITE_BRIDGE(int, sqlite3_column_type, (sqlite3_stmt* stmt, int i), (stmt, i), return SQLITE_NULL)
SQLITE_BRIDGE(sqlite3_int64, sqlite3_column_int64, (sqlite3_stmt* stmt, int i), (stmt, i), return 0)
SQLITE_BRIDGE(double, sqlite3_column_double, (sqlite3_stmt* stmt, int i), (stmt, i), return 0)
SQLITE_BRIDGE(const unsigned char*, sqlite3_column_text, (sqlite3_stmt* stmt, int i), (stmt, i), return nullptr)
SQLITE_BRIDGE(const void*, sqlite3_column_blob, (sqlite3_stmt* stmt, int i), (stmt, i), return nullptr)
SQLITE_BRIDGE(int, sqlite3_column_bytes, (sqlite3_stmt* stmt, int i), (stmt, i), return 0)

// --- backups
SQLITE_BRIDGE(sqlite3_backup*, sqlite3_backup_init, (sqlite3* dest, const char* destName, sqlite3* source, const char* sourceName),
              (dest, destName, source, sourceName), return nullptr)
SQLITE_BRIDGE(int, sqlite3_backup_step, (sqlite3_backup* b, int pages), (b, pages), return SQLITE_MISUSE)
SQLITE_BRIDGE(int, sqlite3_backup_finish, (sqlite3_backup* b), (b), return SQLITE_OK)

// --- SQL functions
SQLITE_BRIDGE(int, sqlite3_create_function,
              (sqlite3* db, const char* name, int args, int flags, void* data,
               void (*func)(sqlite3_context*, int, sqlite3_value**), void (*step)(sqlite3_context*, int, sqlite3_value**),
               void (*final)(sqlite3_context*)),
              (db, name, args, flags, data, func, step, final), return SQLITE_ERROR)
SQLITE_BRIDGE(void*, sqlite3_user_data, (sqlite3_context* c), (c), return nullptr)
SQLITE_BRIDGE(void*, sqlite3_aggregate_context, (sqlite3_context* c, int bytes), (c, bytes), return nullptr)
SQLITE_BRIDGE(int, sqlite3_value_type, (sqlite3_value* v), (v), return SQLITE_NULL)
SQLITE_BRIDGE(int, sqlite3_value_numeric_type, (sqlite3_value* v), (v), return SQLITE_NULL)
SQLITE_BRIDGE(sqlite3_int64, sqlite3_value_int64, (sqlite3_value* v), (v), return 0)
SQLITE_BRIDGE(double, sqlite3_value_double, (sqlite3_value* v), (v), return 0)
SQLITE_BRIDGE(const unsigned char*, sqlite3_value_text, (sqlite3_value* v), (v), return nullptr)
SQLITE_BRIDGE(const void*, sqlite3_value_blob, (sqlite3_value* v), (v), return nullptr)
SQLITE_BRIDGE(int, sqlite3_value_bytes, (sqlite3_value* v), (v), return 0)
SQLITE_BRIDGE(unsigned int, sqlite3_value_subtype, (sqlite3_value* v), (v), return 0)
SQLITE_BRIDGE(void, sqlite3_result_null, (sqlite3_context* c), (c), return)
SQLITE_BRIDGE(void, sqlite3_result_int64, (sqlite3_context* c, sqlite3_int64 v), (c, v), return)
SQLITE_BRIDGE(void, sqlite3_result_double, (sqlite3_context* c, double v), (c, v), return)
SQLITE_BRIDGE(void, sqlite3_result_text, (sqlite3_context* c, const char* v, int n, void (*d)(void*)), (c, v, n, d), return)
SQLITE_BRIDGE(void, sqlite3_result_blob, (sqlite3_context* c, const void* v, int n, void (*d)(void*)), (c, v, n, d), return)
SQLITE_BRIDGE(void, sqlite3_result_value, (sqlite3_context* c, sqlite3_value* v), (c, v), return)
SQLITE_BRIDGE(void, sqlite3_result_error, (sqlite3_context* c, const char* message, int n), (c, message, n), return)
SQLITE_BRIDGE(void, sqlite3_result_subtype, (sqlite3_context* c, unsigned int subtype), (c, subtype), return)

// --- serialize and deserialize (SQLite 3.23+, and only when built with them: no TV has them), by
// the backup API (3.6.11) through a temporary file
namespace {

std::string tempPath() {
  static std::atomic<int> serial{0};
  return "/tmp/rnwebos-sqlite-" + std::to_string(getpid()) + "-" + std::to_string(++serial) + ".db";
}

void removeTemp(const std::string& path) {
  unlink(path.c_str());
  unlink((path + "-journal").c_str());
}

int rawOpen(const char* path, sqlite3** db, int flags) {
  static const auto open = resolve<int (*)(const char*, sqlite3**, int, const char*)>("sqlite3_open_v2");
  if (!open) {
    *db = nullptr;
    return SQLITE_CANTOPEN;
  }
  return open(path, db, flags, nullptr);
}

unsigned char* serializeByBackup(sqlite3* db, const char* schema, sqlite3_int64* size) {
  if (size) *size = -1;
  std::string path = tempPath();
  sqlite3* copy = nullptr;
  unsigned char* out = nullptr;
  if (rawOpen(path.c_str(), &copy, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE) == SQLITE_OK) {
    sqlite3_backup* backup = sqlite3_backup_init(copy, "main", db, schema ? schema : "main");
    int rc = SQLITE_ERROR;
    if (backup) {
      sqlite3_backup_step(backup, -1);
      rc = sqlite3_backup_finish(backup);
    }
    sqlite3_close(copy);
    copy = nullptr;
    if (rc == SQLITE_OK) {
      if (FILE* f = std::fopen(path.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n >= 0 && n < INT_MAX && (out = static_cast<unsigned char*>(sqlite3_malloc(int(n) + 1)))) {
          if (std::fread(out, 1, size_t(n), f) != size_t(n)) {
            sqlite3_free(out);
            out = nullptr;
          } else if (size) {
            *size = n;
          }
        }
        std::fclose(f);
      }
    }
  }
  sqlite3_close(copy);
  removeTemp(path);
  return out;
}

int deserializeByBackup(sqlite3* db, const char* schema, unsigned char* data, sqlite3_int64 size, unsigned flags) {
  schema = schema ? schema : "main";
  std::string path = tempPath();
  bool written = false;
  int pageSize = 0;
  if (size >= 100 && std::memcmp(data, "SQLite format 3", 16) == 0) {
    pageSize = (data[16] << 8) | data[17];
    if (pageSize == 1) pageSize = 65536;
  }
  if (FILE* f = std::fopen(path.c_str(), "wb")) {
    written = std::fwrite(data, 1, size_t(size), f) == size_t(size);
    written = std::fclose(f) == 0 && written;
  }
  if (flags & SQLITE_DESERIALIZE_FREEONCLOSE) sqlite3_free(data);
  if (!written) {
    removeTemp(path);
    return SQLITE_IOERR;
  }
  // an in-memory database takes a backup only of its own page size
  if (pageSize) {
    std::string pragma = "PRAGMA \"" + std::string(schema) + "\".page_size = " + std::to_string(pageSize);
    sqlite3_exec(db, pragma.c_str(), nullptr, nullptr, nullptr);
  }
  sqlite3* source = nullptr;
  int rc = rawOpen(path.c_str(), &source, SQLITE_OPEN_READONLY);
  if (rc == SQLITE_OK) {
    sqlite3_backup* backup = sqlite3_backup_init(db, schema, source, "main");
    rc = SQLITE_ERROR;
    if (backup) {
      sqlite3_backup_step(backup, -1);
      rc = sqlite3_backup_finish(backup);
    }
  }
  sqlite3_close(source);
  removeTemp(path);
  return rc;
}

} // namespace

extern "C" unsigned char* sqlite3_serialize(sqlite3* db, const char* schema, sqlite3_int64* size, unsigned int flags) {
  static const auto fn = resolve<unsigned char* (*)(sqlite3*, const char*, sqlite3_int64*, unsigned int)>("sqlite3_serialize");
  if (fn) return fn(db, schema, size, flags);
  if (flags & SQLITE_SERIALIZE_NOCOPY) return nullptr;
  return serializeByBackup(db, schema, size);
}

extern "C" int sqlite3_deserialize(sqlite3* db, const char* schema, unsigned char* data, sqlite3_int64 size,
                                   sqlite3_int64 bufferSize, unsigned flags) {
  static const auto fn = resolve<int (*)(sqlite3*, const char*, unsigned char*, sqlite3_int64, sqlite3_int64, unsigned)>(
      "sqlite3_deserialize");
  if (fn) return fn(db, schema, data, size, bufferSize, flags);
  return deserializeByBackup(db, schema, data, size, flags);
}

// --- SQL functions the TV's SQLite lacks
namespace rnwebos::sqlite {
namespace {

using json = nlohmann::ordered_json;
constexpr unsigned kJsonSubtype = 'J'; // as SQLite's JSON1 marks JSON text

bool subtypes() { // sqlite3_value_subtype: 3.9+
  static const bool has = resolve<void*>("sqlite3_value_subtype") != nullptr;
  return has;
}

// Without subtypes (SQLite before 3.9) a function can't tell JSON text from a string: the JSON
// this file returned last is remembered instead, so json_object('a', json_array(1, 2)) nests.
std::mutex g_recentLock; // databases run on their own threads
std::deque<std::string>& recentJson() {
  static std::deque<std::string> recent;
  return recent;
}

std::string text(sqlite3_value* v) {
  const unsigned char* t = sqlite3_value_text(v);
  return t ? std::string(reinterpret_cast<const char*>(t), size_t(sqlite3_value_bytes(v))) : std::string();
}

void resultText(sqlite3_context* c, const std::string& s) {
  sqlite3_result_text(c, s.data(), int(s.size()), SQLITE_TRANSIENT);
}

void resultJson(sqlite3_context* c, const json& j) {
  std::string s = j.dump(-1, ' ', false, json::error_handler_t::replace);
  resultText(c, s);
  if (subtypes()) {
    sqlite3_result_subtype(c, kJsonSubtype);
  } else {
    std::lock_guard lock(g_recentLock);
    auto& recent = recentJson();
    recent.push_back(std::move(s));
    if (recent.size() > 64) recent.pop_front();
  }
}

bool isJsonArgument(sqlite3_value* v) {
  if (subtypes()) return sqlite3_value_subtype(v) == kJsonSubtype;
  std::string s = text(v);
  std::lock_guard lock(g_recentLock);
  for (const auto& r : recentJson())
    if (r == s) return true;
  return false;
}

bool parse(sqlite3_value* v, json& out) {
  if (sqlite3_value_type(v) == SQLITE_BLOB) return false;
  out = json::parse(text(v), nullptr, false);
  return !out.is_discarded();
}

// an SQL value as a JSON value; false for a BLOB
bool toJson(sqlite3_value* v, json& out) {
  switch (sqlite3_value_type(v)) {
    case SQLITE_NULL: out = nullptr; return true;
    case SQLITE_INTEGER: out = sqlite3_value_int64(v); return true;
    case SQLITE_FLOAT: {
      double d = sqlite3_value_double(v);
      out = std::isfinite(d) ? json(d) : json(nullptr);
      return true;
    }
    case SQLITE_TEXT:
      if (isJsonArgument(v) && parse(v, out)) return true;
      out = text(v);
      return true;
    default: return false;
  }
}

// a JSON value as an SQL result: objects and arrays as JSON text
void resultValue(sqlite3_context* c, const json& j) {
  if (j.is_null()) sqlite3_result_null(c);
  else if (j.is_boolean()) sqlite3_result_int64(c, j.get<bool>() ? 1 : 0);
  else if (j.is_number_integer() && !j.is_number_unsigned()) sqlite3_result_int64(c, j.get<int64_t>());
  else if (j.is_number_unsigned())
    j.get<uint64_t>() <= uint64_t(INT64_MAX) ? sqlite3_result_int64(c, sqlite3_int64(j.get<uint64_t>()))
                                             : sqlite3_result_double(c, double(j.get<uint64_t>()));
  else if (j.is_number_float()) sqlite3_result_double(c, j.get<double>());
  else if (j.is_string()) resultText(c, j.get<std::string>());
  else resultJson(c, j);
}

const char* typeName(const json& j) {
  if (j.is_null()) return "null";
  if (j.is_boolean()) return j.get<bool>() ? "true" : "false";
  if (j.is_number_float()) return "real";
  if (j.is_number()) return "integer";
  if (j.is_string()) return "text";
  return j.is_array() ? "array" : "object";
}

// $, .key, ."key", [N], [#], [#-N]
struct Step {
  bool index;
  std::string key;
  long long n;
  bool fromEnd;
};

bool parsePath(const std::string& p, std::vector<Step>& out) {
  if (p.empty() || p[0] != '$') return false;
  size_t i = 1;
  while (i < p.size()) {
    if (p[i] == '.') {
      ++i;
      std::string key;
      if (i < p.size() && p[i] == '"') {
        size_t end = p.find('"', i + 1);
        if (end == std::string::npos) return false;
        key = p.substr(i + 1, end - i - 1);
        i = end + 1;
      } else {
        size_t start = i;
        while (i < p.size() && p[i] != '.' && p[i] != '[') ++i;
        key = p.substr(start, i - start);
        if (key.empty()) return false;
      }
      out.push_back({false, key, 0, false});
    } else if (p[i] == '[') {
      ++i;
      Step s{true, "", 0, false};
      if (i < p.size() && p[i] == '#') {
        s.fromEnd = true;
        ++i;
        if (i < p.size() && p[i] == '-') {
          ++i;
          if (i >= p.size() || !std::isdigit(static_cast<unsigned char>(p[i]))) return false;
        }
      } else if (i >= p.size() || !std::isdigit(static_cast<unsigned char>(p[i]))) {
        return false;
      }
      while (i < p.size() && std::isdigit(static_cast<unsigned char>(p[i]))) s.n = s.n * 10 + (p[i++] - '0');
      if (i >= p.size() || p[i] != ']') return false;
      ++i;
      out.push_back(s);
    } else {
      return false;
    }
  }
  return true;
}

bool path(sqlite3_context* c, sqlite3_value* v, std::vector<Step>& out) {
  std::string p = text(v);
  if (parsePath(p, out)) return true;
  std::string message = "JSON path error near '" + p + "'";
  sqlite3_result_error(c, message.c_str(), -1);
  return false;
}

json* find(json& root, const std::vector<Step>& steps, size_t count) {
  json* at = &root;
  for (size_t k = 0; k < count; ++k) {
    const Step& s = steps[k];
    if (s.index) {
      if (!at->is_array()) return nullptr;
      long long size = (long long)at->size(), n = s.fromEnd ? size - s.n : s.n;
      if (n < 0 || n >= size) return nullptr;
      at = &(*at)[size_t(n)];
    } else {
      if (!at->is_object()) return nullptr;
      auto it = at->find(s.key);
      if (it == at->end()) return nullptr;
      at = &*it;
    }
  }
  return at;
}

enum class Edit { Insert, Replace, Set };

void edit(json& root, const std::vector<Step>& steps, const json& value, Edit mode) {
  if (steps.empty()) {
    if (mode != Edit::Insert) root = value;
    return;
  }
  json* at = &root;
  for (size_t k = 0; k < steps.size(); ++k) {
    const Step& s = steps[k];
    bool last = k + 1 == steps.size();
    if (s.index) {
      if (!at->is_array()) return;
      long long size = (long long)at->size(), n = s.fromEnd ? size - s.n : s.n;
      if (s.fromEnd && s.n == 0) { // [#]: after the end
        if (mode == Edit::Replace) return;
        if (last) {
          at->push_back(value);
          return;
        }
        if (steps[k + 1].index) return;
        at->push_back(json::object());
        at = &at->back();
        continue;
      }
      if (n < 0 || n >= size) return;
      if (last) {
        if (mode != Edit::Insert) (*at)[size_t(n)] = value;
        return;
      }
      at = &(*at)[size_t(n)];
    } else {
      if (!at->is_object()) return;
      auto it = at->find(s.key);
      if (last) {
        if (it == at->end()) {
          if (mode != Edit::Replace) (*at)[s.key] = value;
        } else if (mode != Edit::Insert) {
          *it = value;
        }
        return;
      }
      if (it == at->end()) {
        if (mode == Edit::Replace || steps[k + 1].index) return;
        (*at)[s.key] = json::object();
        it = at->find(s.key);
      }
      at = &*it;
    }
  }
}

void jsonFn(sqlite3_context* c, int, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  resultJson(c, j);
}

void jsonValid(sqlite3_context* c, int, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  sqlite3_result_int64(c, parse(a[0], j) ? 1 : 0);
}

void jsonType(sqlite3_context* c, int n, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  std::vector<Step> steps;
  if (n > 1 && !path(c, a[1], steps)) return;
  json* at = find(j, steps, steps.size());
  if (!at) return sqlite3_result_null(c);
  sqlite3_result_text(c, typeName(*at), -1, SQLITE_STATIC);
}

void jsonArrayLength(sqlite3_context* c, int n, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  std::vector<Step> steps;
  if (n > 1 && !path(c, a[1], steps)) return;
  json* at = find(j, steps, steps.size());
  if (!at) return sqlite3_result_null(c);
  sqlite3_result_int64(c, at->is_array() ? sqlite3_int64(at->size()) : 0);
}

void jsonExtract(sqlite3_context* c, int n, sqlite3_value** a) {
  if (n < 2) return sqlite3_result_error(c, "json_extract() needs a path", -1);
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  json all = json::array();
  for (int i = 1; i < n; ++i) {
    if (sqlite3_value_type(a[i]) == SQLITE_NULL) return sqlite3_result_null(c);
    std::vector<Step> steps;
    if (!path(c, a[i], steps)) return;
    json* at = find(j, steps, steps.size());
    if (n == 2) return at ? resultValue(c, *at) : sqlite3_result_null(c);
    all.push_back(at ? *at : json(nullptr));
  }
  resultJson(c, all);
}

void jsonArray(sqlite3_context* c, int n, sqlite3_value** a) {
  json out = json::array();
  for (int i = 0; i < n; ++i) {
    json v;
    if (!toJson(a[i], v)) return sqlite3_result_error(c, "JSON cannot hold BLOB values", -1);
    out.push_back(std::move(v));
  }
  resultJson(c, out);
}

void jsonObject(sqlite3_context* c, int n, sqlite3_value** a) {
  if (n % 2) return sqlite3_result_error(c, "json_object() requires an even number of arguments", -1);
  json out = json::object();
  for (int i = 0; i < n; i += 2) {
    if (sqlite3_value_type(a[i]) != SQLITE_TEXT) return sqlite3_result_error(c, "json_object() labels must be TEXT", -1);
    json v;
    if (!toJson(a[i + 1], v)) return sqlite3_result_error(c, "JSON cannot hold BLOB values", -1);
    out[text(a[i])] = std::move(v);
  }
  resultJson(c, out);
}

template <Edit mode>
void jsonEdit(sqlite3_context* c, int n, sqlite3_value** a) {
  if (n % 2 == 0) return sqlite3_result_error(c, "json_insert(), json_replace() and json_set() need a path and a value for each change", -1);
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  for (int i = 1; i < n; i += 2) {
    if (sqlite3_value_type(a[i]) == SQLITE_NULL) return sqlite3_result_null(c);
    std::vector<Step> steps;
    if (!path(c, a[i], steps)) return;
    json v;
    if (!toJson(a[i + 1], v)) return sqlite3_result_error(c, "JSON cannot hold BLOB values", -1);
    edit(j, steps, v, mode);
  }
  resultJson(c, j);
}

void jsonRemove(sqlite3_context* c, int n, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  json j;
  if (!parse(a[0], j)) return sqlite3_result_error(c, "malformed JSON", -1);
  for (int i = 1; i < n; ++i) {
    if (sqlite3_value_type(a[i]) == SQLITE_NULL) return sqlite3_result_null(c);
    std::vector<Step> steps;
    if (!path(c, a[i], steps)) return;
    if (steps.empty()) return sqlite3_result_null(c);
    json* parent = find(j, steps, steps.size() - 1);
    const Step& s = steps.back();
    if (!parent) continue;
    if (s.index && parent->is_array()) {
      long long size = (long long)parent->size(), at = s.fromEnd ? size - s.n : s.n;
      if (at >= 0 && at < size) parent->erase(size_t(at));
    } else if (!s.index && parent->is_object()) {
      parent->erase(s.key);
    }
  }
  resultJson(c, j);
}

void jsonPatch(sqlite3_context* c, int, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL || sqlite3_value_type(a[1]) == SQLITE_NULL) return sqlite3_result_null(c);
  json target, patch;
  if (!parse(a[0], target) || !parse(a[1], patch)) return sqlite3_result_error(c, "malformed JSON", -1);
  target.merge_patch(patch);
  resultJson(c, target);
}

void jsonQuote(sqlite3_context* c, int, sqlite3_value** a) {
  json v;
  if (!toJson(a[0], v)) return sqlite3_result_error(c, "JSON cannot hold BLOB values", -1);
  resultJson(c, v);
}

// json_group_array(X), json_group_object(N, V)
template <bool object>
void jsonGroupStep(sqlite3_context* c, int, sqlite3_value** a) {
  auto** slot = static_cast<json**>(sqlite3_aggregate_context(c, sizeof(json*)));
  if (!slot) return;
  if (!*slot) *slot = new json(object ? json::object() : json::array());
  json v;
  if (!toJson(a[object ? 1 : 0], v)) return sqlite3_result_error(c, "JSON cannot hold BLOB values", -1);
  if (object) {
    if (sqlite3_value_type(a[0]) != SQLITE_NULL) (**slot)[text(a[0])] = std::move(v);
  } else {
    (*slot)->push_back(std::move(v));
  }
}

template <bool object>
void jsonGroupFinal(sqlite3_context* c) {
  auto** slot = static_cast<json**>(sqlite3_aggregate_context(c, 0));
  json* j = slot ? *slot : nullptr;
  resultJson(c, j ? *j : json(object ? json::object() : json::array()));
  delete j;
}

// --- math (SQLite 3.35): NULL for a non-number or outside the function's domain
double number(sqlite3_value* v, bool& ok) {
  int type = sqlite3_value_numeric_type(v);
  ok = type == SQLITE_INTEGER || type == SQLITE_FLOAT;
  return ok ? sqlite3_value_double(v) : 0;
}

void resultNumber(sqlite3_context* c, double d) {
  if (std::isnan(d)) sqlite3_result_null(c);
  else sqlite3_result_double(c, d);
}

void math1(sqlite3_context* c, int, sqlite3_value** a) {
  auto fn = reinterpret_cast<double (*)(double)>(sqlite3_user_data(c));
  bool ok;
  double x = number(a[0], ok);
  if (!ok) return sqlite3_result_null(c);
  resultNumber(c, fn(x));
}

double degrees(double x) { return x * 180.0 / M_PI; }
double radians(double x) { return x * M_PI / 180.0; }
double ln(double x) { return x > 0 ? std::log(x) : NAN; }
double log10x(double x) { return x > 0 ? std::log10(x) : NAN; }
double log2x(double x) { return x > 0 ? std::log2(x) : NAN; }
double sqrtx(double x) { return x >= 0 ? std::sqrt(x) : NAN; }

// ceil, floor, trunc: an integer stays an integer
void rounding(sqlite3_context* c, int, sqlite3_value** a) {
  auto fn = reinterpret_cast<double (*)(double)>(sqlite3_user_data(c));
  int type = sqlite3_value_numeric_type(a[0]);
  if (type == SQLITE_INTEGER) return sqlite3_result_int64(c, sqlite3_value_int64(a[0]));
  if (type != SQLITE_FLOAT) return sqlite3_result_null(c);
  sqlite3_result_double(c, fn(sqlite3_value_double(a[0])));
}

void logFn(sqlite3_context* c, int n, sqlite3_value** a) { // log(X): base 10; log(B, X)
  bool ok;
  double x = number(a[n - 1], ok);
  if (!ok) return sqlite3_result_null(c);
  if (n == 1) return resultNumber(c, log10x(x));
  double b = number(a[0], ok);
  if (!ok || b <= 0 || b == 1) return sqlite3_result_null(c);
  resultNumber(c, ln(x) / std::log(b));
}

void math2(sqlite3_context* c, int, sqlite3_value** a) {
  auto fn = reinterpret_cast<double (*)(double, double)>(sqlite3_user_data(c));
  bool ok1, ok2;
  double x = number(a[0], ok1), y = number(a[1], ok2);
  if (!ok1 || !ok2) return sqlite3_result_null(c);
  resultNumber(c, fn(x, y));
}

double atan2x(double y, double x) { return std::atan2(y, x); }
double powx(double x, double y) { return std::pow(x, y); }
double modx(double x, double y) { return y == 0 ? NAN : std::fmod(x, y); }

void pi(sqlite3_context* c, int, sqlite3_value**) { sqlite3_result_double(c, M_PI); }

// --- other functions
void iif(sqlite3_context* c, int, sqlite3_value** a) {
  bool yes = sqlite3_value_type(a[0]) != SQLITE_NULL && sqlite3_value_double(a[0]) != 0;
  sqlite3_result_value(c, a[yes ? 1 : 2]);
}

void concat(sqlite3_context* c, int n, sqlite3_value** a) {
  std::string out;
  for (int i = 0; i < n; ++i)
    if (sqlite3_value_type(a[i]) != SQLITE_NULL) out += text(a[i]);
  resultText(c, out);
}

void concatWs(sqlite3_context* c, int n, sqlite3_value** a) {
  if (n < 1 || sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  std::string separator = text(a[0]), out;
  bool first = true;
  for (int i = 1; i < n; ++i) {
    if (sqlite3_value_type(a[i]) == SQLITE_NULL) continue;
    if (!first) out += separator;
    out += text(a[i]);
    first = false;
  }
  resultText(c, out);
}

void unhex(sqlite3_context* c, int n, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL || (n > 1 && sqlite3_value_type(a[1]) == SQLITE_NULL)) return sqlite3_result_null(c);
  std::string in = text(a[0]), ignore = n > 1 ? text(a[1]) : std::string(), out;
  int high = -1;
  for (char ch : in) {
    int d = std::isdigit(static_cast<unsigned char>(ch)) ? ch - '0'
            : (ch >= 'a' && ch <= 'f') ? ch - 'a' + 10 : (ch >= 'A' && ch <= 'F') ? ch - 'A' + 10 : -1;
    if (d < 0) {
      if (high < 0 && ignore.find(ch) != std::string::npos) continue;
      return sqlite3_result_null(c);
    }
    if (high < 0) high = d;
    else {
      out.push_back(char(high * 16 + d));
      high = -1;
    }
  }
  if (high >= 0) return sqlite3_result_null(c);
  sqlite3_result_blob(c, out.data(), int(out.size()), SQLITE_TRANSIENT);
}

void octetLength(sqlite3_context* c, int, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  if (sqlite3_value_type(a[0]) == SQLITE_BLOB) sqlite3_value_blob(a[0]);
  else sqlite3_value_text(a[0]);
  sqlite3_result_int64(c, sqlite3_value_bytes(a[0]));
}

void passThrough(sqlite3_context* c, int, sqlite3_value** a) { sqlite3_result_value(c, a[0]); } // likely, unlikely, likelihood

// string_agg(X, SEPARATOR), as group_concat(X, SEPARATOR)
void stringAggStep(sqlite3_context* c, int, sqlite3_value** a) {
  if (sqlite3_value_type(a[0]) == SQLITE_NULL) return;
  auto** slot = static_cast<std::string**>(sqlite3_aggregate_context(c, sizeof(std::string*)));
  if (!slot) return;
  if (!*slot) *slot = new std::string(text(a[0]));
  else **slot += text(a[1]) + text(a[0]);
}

void stringAggFinal(sqlite3_context* c) {
  auto** slot = static_cast<std::string**>(sqlite3_aggregate_context(c, 0));
  std::string* s = slot ? *slot : nullptr;
  if (s) resultText(c, *s);
  else sqlite3_result_null(c);
  delete s;
}

// printf(FORMAT, ...) and format(): SQLite's conversions d i u f e E g G x X o c s z q Q w %
void printfFn(sqlite3_context* c, int n, sqlite3_value** a) {
  if (n < 1 || sqlite3_value_type(a[0]) == SQLITE_NULL) return sqlite3_result_null(c);
  std::string format = text(a[0]), out;
  int next = 1;
  auto arg = [&]() -> sqlite3_value* { return next < n ? a[next++] : nullptr; };
  for (size_t i = 0; i < format.size(); ++i) {
    if (format[i] != '%') {
      out.push_back(format[i]);
      continue;
    }
    std::string spec = "%";
    ++i;
    while (i < format.size() && std::strchr("-+ #0,!", format[i])) {
      if (format[i] != ',' && format[i] != '!') spec.push_back(format[i]);
      ++i;
    }
    if (i < format.size() && format[i] == '*') {
      sqlite3_value* w = arg();
      spec += std::to_string(w ? sqlite3_value_int64(w) : 0);
      ++i;
    }
    while (i < format.size() && std::isdigit(static_cast<unsigned char>(format[i]))) spec.push_back(format[i++]);
    int precision = -1;
    if (i < format.size() && format[i] == '.') {
      ++i;
      precision = 0;
      if (i < format.size() && format[i] == '*') {
        sqlite3_value* p = arg();
        precision = p ? int(sqlite3_value_int64(p)) : 0;
        ++i;
      } else {
        while (i < format.size() && std::isdigit(static_cast<unsigned char>(format[i]))) precision = precision * 10 + (format[i++] - '0');
      }
      spec += "." + std::to_string(precision);
    }
    while (i < format.size() && format[i] == 'l') ++i;
    if (i >= format.size()) break;
    char conversion = format[i];
    char buffer[512];
    sqlite3_value* v = nullptr;
    switch (conversion) {
      case '%': out.push_back('%'); break;
      case 'd': case 'i': case 'u': case 'x': case 'X': case 'o': {
        v = arg();
        long long x = v ? sqlite3_value_int64(v) : 0;
        std::snprintf(buffer, sizeof buffer, (spec + "ll" + (conversion == 'i' ? 'd' : conversion)).c_str(), x);
        out += buffer;
        break;
      }
      case 'f': case 'e': case 'E': case 'g': case 'G': {
        v = arg();
        std::snprintf(buffer, sizeof buffer, (spec + conversion).c_str(), v ? sqlite3_value_double(v) : 0.0);
        out += buffer;
        break;
      }
      case 'c': {
        v = arg();
        std::string s = v ? text(v) : std::string();
        std::snprintf(buffer, sizeof buffer, (spec + 'c').c_str(), s.empty() ? 0 : s[0]);
        out += buffer;
        break;
      }
      case 's': case 'z': case 'q': case 'Q': case 'w': {
        v = arg();
        bool null = !v || sqlite3_value_type(v) == SQLITE_NULL;
        std::string s = null ? std::string() : text(v);
        if (precision >= 0 && size_t(precision) < s.size()) s.resize(size_t(precision));
        if (conversion == 'q' || conversion == 'Q' || conversion == 'w') {
          char quote = conversion == 'w' ? '"' : '\'';
          std::string quoted;
          for (char ch : s) {
            quoted.push_back(ch);
            if (ch == quote) quoted.push_back(ch);
          }
          s = conversion == 'Q' ? (null ? "NULL" : "'" + quoted + "'") : quoted;
        }
        std::string width = spec.substr(0, spec.find('.'));
        std::snprintf(buffer, sizeof buffer, (width + "s").c_str(), "");
        size_t pad = std::strlen(buffer);
        bool left = width.find('-') != std::string::npos;
        if (pad > s.size()) s = left ? s + std::string(pad - s.size(), ' ') : std::string(pad - s.size(), ' ') + s;
        out += s;
        break;
      }
      default: break; // %n and unknown conversions: nothing
    }
  }
  resultText(c, out);
}

using Fn = void (*)(sqlite3_context*, int, sqlite3_value**);
struct Function {
  const char* name;
  int args;
  Fn fn;
  void* data = nullptr;
  Fn step = nullptr;
  void (*final)(sqlite3_context*) = nullptr;
};

void* unary(double (*fn)(double)) { return reinterpret_cast<void*>(fn); }
void* binary(double (*fn)(double, double)) { return reinterpret_cast<void*>(fn); }
double (*const kCeil)(double) = static_cast<double (*)(double)>(std::ceil);
double (*const kFloor)(double) = static_cast<double (*)(double)>(std::floor);
double (*const kTrunc)(double) = static_cast<double (*)(double)>(std::trunc);

// each group: a probe the TV's SQLite fails to prepare when it lacks them, and the functions
struct Group {
  const char* probe;
  std::vector<Function> functions;
};

const std::vector<Group>& groups() {
  static const std::vector<Group> all = {
      {"SELECT json('1')",
       {{"json", 1, jsonFn},
        {"json_valid", 1, jsonValid},
        {"json_type", 1, jsonType},
        {"json_type", 2, jsonType},
        {"json_array_length", 1, jsonArrayLength},
        {"json_array_length", 2, jsonArrayLength},
        {"json_extract", -1, jsonExtract},
        {"json_array", -1, jsonArray},
        {"json_object", -1, jsonObject},
        {"json_insert", -1, jsonEdit<Edit::Insert>},
        {"json_replace", -1, jsonEdit<Edit::Replace>},
        {"json_set", -1, jsonEdit<Edit::Set>},
        {"json_remove", -1, jsonRemove},
        {"json_patch", 2, jsonPatch},
        {"json_quote", 1, jsonQuote},
        {"json_group_array", 1, nullptr, nullptr, jsonGroupStep<false>, jsonGroupFinal<false>},
        {"json_group_object", 2, nullptr, nullptr, jsonGroupStep<true>, jsonGroupFinal<true>}}},
      {"SELECT sqrt(4)",
       {{"acos", 1, math1, unary([](double x) { return std::acos(x); })},
        {"asin", 1, math1, unary([](double x) { return std::asin(x); })},
        {"atan", 1, math1, unary([](double x) { return std::atan(x); })},
        {"acosh", 1, math1, unary([](double x) { return std::acosh(x); })},
        {"asinh", 1, math1, unary([](double x) { return std::asinh(x); })},
        {"atanh", 1, math1, unary([](double x) { return std::atanh(x); })},
        {"cos", 1, math1, unary([](double x) { return std::cos(x); })},
        {"sin", 1, math1, unary([](double x) { return std::sin(x); })},
        {"tan", 1, math1, unary([](double x) { return std::tan(x); })},
        {"cosh", 1, math1, unary([](double x) { return std::cosh(x); })},
        {"sinh", 1, math1, unary([](double x) { return std::sinh(x); })},
        {"tanh", 1, math1, unary([](double x) { return std::tanh(x); })},
        {"exp", 1, math1, unary([](double x) { return std::exp(x); })},
        {"ln", 1, math1, unary(ln)},
        {"log10", 1, math1, unary(log10x)},
        {"log2", 1, math1, unary(log2x)},
        {"sqrt", 1, math1, unary(sqrtx)},
        {"degrees", 1, math1, unary(degrees)},
        {"radians", 1, math1, unary(radians)},
        {"ceil", 1, rounding, unary(kCeil)},
        {"ceiling", 1, rounding, unary(kCeil)},
        {"floor", 1, rounding, unary(kFloor)},
        {"trunc", 1, rounding, unary(kTrunc)},
        {"log", 1, logFn},
        {"log", 2, logFn},
        {"atan2", 2, math2, binary(atan2x)},
        {"pow", 2, math2, binary(powx)},
        {"power", 2, math2, binary(powx)},
        {"mod", 2, math2, binary(modx)},
        {"pi", 0, pi}}},
      {"SELECT iif(1, 2, 3)", {{"iif", 3, iif}}},
      {"SELECT concat('a')", {{"concat", -1, concat}}},
      {"SELECT concat_ws(',', 'a')", {{"concat_ws", -1, concatWs}}},
      {"SELECT printf('%d', 1)", {{"printf", -1, printfFn}}},
      {"SELECT format('%d', 1)", {{"format", -1, printfFn}}},
      {"SELECT unhex('00')", {{"unhex", 1, unhex}, {"unhex", 2, unhex}}},
      {"SELECT octet_length('a')", {{"octet_length", 1, octetLength}}},
      {"SELECT string_agg('a', ',')", {{"string_agg", 2, nullptr, nullptr, stringAggStep, stringAggFinal}}},
      {"SELECT likely(1)", {{"likely", 1, passThrough}}},
      {"SELECT unlikely(1)", {{"unlikely", 1, passThrough}}},
      {"SELECT likelihood(1, 0.5)", {{"likelihood", 2, passThrough}}},
  };
  return all;
}

std::mutex g_missingLock;
bool g_probed = false;
std::vector<const Group*> g_missing;

bool prepares(sqlite3* db, const char* sql) {
  sqlite3_stmt* stmt = nullptr;
  int rc = sqlite3_prepare_v2(db, sql, -1, &stmt, nullptr);
  sqlite3_finalize(stmt);
  return rc == SQLITE_OK;
}

void addMissingFunctions(sqlite3* db) {
  std::lock_guard lock(g_missingLock);
  if (!g_probed) {
    g_probed = true;
    std::string added;
    for (const Group& g : groups()) {
      if (prepares(db, g.probe)) continue;
      g_missing.push_back(&g);
      added += (added.empty() ? "" : ", ") + std::string(g.functions[0].name);
    }
    std::fprintf(stderr, "[sqlite] added: %s\n", added.empty() ? "none" : added.c_str());
  }
  // SQLITE_DETERMINISTIC is 3.8.3's; older SQLite refuses unknown flags
  int flags = SQLITE_UTF8 | (version() >= 3008003 ? SQLITE_DETERMINISTIC : 0);
  for (const Group* g : g_missing)
    for (const Function& f : g->functions) sqlite3_create_function(db, f.name, f.args, flags, f.data, f.fn, f.step, f.final);
}

// INSERT INTO t (c, ...) VALUES (...) ON CONFLICT [(k, ...)] DO NOTHING  ->  INSERT OR IGNORE
// ... ON CONFLICT (k, ...) DO UPDATE SET c = excluded.c, ...  ->  INSERT OR REPLACE, when that
//   does the same: the insert names every column of t, and sets every one not in the conflict
//   target from excluded (REPLACE writes a whole new row). Anything else: "" (not rewritten).
// The text must be the one statement (an optional ';' at the end).
std::string identifier(std::string s) {
  s.erase(0, s.find_first_not_of(" \t\r\n"));
  s.erase(s.find_last_not_of(" \t\r\n") + 1);
  if (s.size() >= 2 && ((s[0] == '"' && s.back() == '"') || (s[0] == '`' && s.back() == '`') || (s[0] == '[' && s.back() == ']')))
    s = s.substr(1, s.size() - 2);
  for (char& ch : s) ch = char(std::tolower(static_cast<unsigned char>(ch)));
  return s;
}

std::vector<std::string> identifiers(const std::string& list) {
  std::vector<std::string> out;
  size_t start = 0;
  for (size_t i = 0; i <= list.size(); ++i) {
    if (i == list.size() || list[i] == ',') {
      out.push_back(identifier(list.substr(start, i - start)));
      start = i + 1;
    }
  }
  return out;
}

} // namespace

std::string rewriteUpsert(sqlite3* db, const std::string& sql) {
  static const std::regex upsert(
      R"(^\s*INSERT\s+INTO\s+("[^"]+"|`[^`]+`|\[[^\]]+\]|[\w$]+)\s*\(([^()]*)\)\s*(VALUES\s*\(.*\))\s*)"
      R"(ON\s+CONFLICT\s*(?:\(([^()]*)\))?\s*DO\s+(NOTHING|UPDATE\s+SET\s+([^;]*?))\s*;?\s*$)",
      std::regex::icase);
  std::smatch m;
  // libstdc++'s regex recurses per character: a long statement (a bulk insert) is not tried
  if (sql.size() > 4096 || !std::regex_match(sql, m, upsert)) return {};
  std::string table = m[1].str(), columns = m[2].str(), values = m[3].str();
  if (std::toupper(static_cast<unsigned char>(m[5].str()[0])) == 'N')
    return "INSERT OR IGNORE INTO " + table + " (" + columns + ") " + values;
  if (!m[4].matched) return {};
  std::vector<std::string> inserted = identifiers(columns), target = identifiers(m[4].str());
  auto contains = [](const std::vector<std::string>& list, const std::string& name) {
    return std::find(list.begin(), list.end(), name) != list.end();
  };
  // SET c = excluded.c, ...
  static const std::regex assignment(R"(^\s*("[^"]+"|`[^`]+`|\[[^\]]+\]|[\w$]+)\s*=\s*excluded\s*\.\s*("[^"]+"|`[^`]+`|\[[^\]]+\]|[\w$]+)\s*$)",
                                         std::regex::icase);
  std::vector<std::string> set;
  for (const std::string& part : [&] {
         std::vector<std::string> parts;
         std::string list = m[6].str();
         size_t start = 0;
         for (size_t i = 0; i <= list.size(); ++i)
           if (i == list.size() || list[i] == ',') {
             parts.push_back(list.substr(start, i - start));
             start = i + 1;
           }
         return parts;
       }()) {
    std::smatch a;
    if (!std::regex_match(part, a, assignment) || identifier(a[1].str()) != identifier(a[2].str())) return {};
    set.push_back(identifier(a[1].str()));
  }
  for (const std::string& c : inserted)
    if (!contains(target, c) && !contains(set, c)) return {};
  // every column of the table is inserted (PRAGMA table_info: one row per column, its name second)
  std::string pragma = "PRAGMA table_info(" + table + ")";
  sqlite3_stmt* info = nullptr;
  if (sqlite3_prepare_v2(db, pragma.c_str(), -1, &info, nullptr) != SQLITE_OK) return {};
  bool all = true, any = false;
  while (sqlite3_step(info) == SQLITE_ROW) {
    any = true;
    const unsigned char* name = sqlite3_column_text(info, 1);
    if (!name || !contains(inserted, identifier(reinterpret_cast<const char*>(name)))) all = false;
  }
  sqlite3_finalize(info);
  if (!any || !all) return {};
  return "INSERT OR REPLACE INTO " + table + " (" + columns + ") " + values;
}

int version() { return lib().version; }

bool has(const char* function) { return resolve<void*>(function) != nullptr; }

std::string addedFunctions() {
  std::lock_guard lock(g_missingLock);
  std::string out;
  const char* previous = "";
  for (const Group* g : g_missing) {
    for (const Function& f : g->functions) {
      if (std::strcmp(f.name, previous) == 0) continue; // the same function with another arity
      out += (out.empty() ? "" : ", ") + std::string(f.name);
      previous = f.name;
    }
  }
  return out;
}

} // namespace rnwebos::sqlite

// opening adds the SQL functions the TV's SQLite lacks
extern "C" int sqlite3_open_v2(const char* path, sqlite3** db, int flags, const char* vfs) {
  static const auto fn = rnwebos::sqlite::resolve<int (*)(const char*, sqlite3**, int, const char*)>("sqlite3_open_v2");
  if (!fn) {
    *db = nullptr;
    return SQLITE_CANTOPEN;
  }
  int rc = fn(path, db, flags, vfs);
  if (rc == SQLITE_OK) rnwebos::sqlite::addMissingFunctions(*db);
  return rc;
}
