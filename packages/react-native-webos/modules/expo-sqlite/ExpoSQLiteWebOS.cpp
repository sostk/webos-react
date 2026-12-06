// expo-sqlite's native side on webOS: the TurboModule "WebOSSQLite", SQLite (the amalgamation,
// third_party/sqlite, built in with expo-sqlite's options) behind numbered handles. JS
// (compat/expo-modules/ExpoSQLite.js) builds expo-sqlite's NativeDatabase, NativeStatement and
// NativeSession on it. Every call is synchronous, on the JS thread.
//
//   version() -> "3.x.y"
//   open(path, serialized?) -> db          close(db, finalizeStatements)
//   exec(db, sql)                           prepare(db, sql) -> statement
//   run(statement, params, blobParams, asArray) -> {lastInsertRowId, changes, firstRowValues}
//   step(statement) -> values | null        all(statement) -> [values]
//   reset(statement)    finalize(statement)    columnNames(statement) -> [name]
//   inTransaction(db) -> bool   interrupt(db)   filename(db, schema) -> path | ""
//   serialize(db, schema) -> ArrayBuffer    backup(dest, destSchema, source, sourceSchema)
//   loadExtension(db, path, entryPoint?)
//   watch(db): record the database's row changes; changes(db) -> [{databaseName,
//     databaseFilePath, tableName, rowId, typeId}] since the last call
//   sessionCreate(db, schema) -> session    sessionAttach(session, table | null)
//   sessionEnable(session, on)   sessionClose(session)   sessionChangeset(session, inverted) -> ArrayBuffer
//   applyChangeset(db, bytes)    invertChangeset(bytes) -> ArrayBuffer
//
// values: a row's columns: INTEGER and REAL as numbers, TEXT as strings, BLOB as Uint8Array, NULL.
// Errors are thrown as "Error code <n>: <SQLite's message>", as expo-sqlite's Android code words them.
#include <react-native-webos/NativeModule.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "sqlite3.h"

using namespace facebook;

namespace {

struct Change {
  std::string schema, table;
  int op;
  sqlite3_int64 row;
};

struct Database {
  sqlite3* db = nullptr;
  std::vector<Change> changes;
};

struct Statement {
  sqlite3_stmt* stmt = nullptr;
  int db = 0;
};

struct Session {
  sqlite3_session* session = nullptr;
  int db = 0;
};

constexpr size_t kMaxChanges = 100000; // recorded changes JS has not collected (it collects after each call)

std::string errorText(int code, const char* message) {
  return "Error code " + std::to_string(code) + ": " + (message ? message : sqlite3_errstr(code));
}

class SQLiteModule : public react::TurboModule {
 public:
  explicit SQLiteModule(std::shared_ptr<react::CallInvoker> jsInvoker) : TurboModule("WebOSSQLite", std::move(jsInvoker)) {
    def("version", 0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      return jsi::String::createFromAscii(rt, sqlite3_libversion());
    });

    def("open", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      std::string path = a[0].asString(rt).utf8(rt);
      sqlite3* db = nullptr;
      int rc = sqlite3_open_v2(path.c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr);
      if (rc != SQLITE_OK) {
        std::string message = db ? sqlite3_errmsg(db) : sqlite3_errstr(rc);
        sqlite3_close(db);
        throw jsi::JSError(rt, "Could not open database " + path + ". " + message);
      }
      if (a[1].isObject()) { // a serialized database, into this in-memory one
        auto [data, size] = bytes(rt, a[1]);
        auto* copy = static_cast<unsigned char*>(sqlite3_malloc64(size ? size : 1));
        if (size) std::memcpy(copy, data, size);
        rc = sqlite3_deserialize(db, "main", copy, sqlite3_int64(size), sqlite3_int64(size),
                                 SQLITE_DESERIALIZE_FREEONCLOSE | SQLITE_DESERIALIZE_RESIZEABLE);
        if (rc != SQLITE_OK) {
          std::string message = errorText(rc, sqlite3_errmsg(db));
          sqlite3_close(db);
          throw jsi::JSError(rt, message);
        }
      }
      int id = m.next_++;
      m.dbs_[id] = std::make_unique<Database>();
      m.dbs_[id]->db = db;
      return id;
    });

    def("close", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      int id = int(a[0].asNumber());
      Database& d = m.database(rt, a[0]);
      for (auto it = m.sessions_.begin(); it != m.sessions_.end();) { // a session must go before its database
        if (it->second.db == id) {
          sqlite3session_delete(it->second.session);
          it = m.sessions_.erase(it);
        } else {
          ++it;
        }
      }
      if (a[1].isBool() && a[1].getBool()) {
        for (auto it = m.stmts_.begin(); it != m.stmts_.end();) {
          if (it->second.db == id) {
            sqlite3_finalize(it->second.stmt);
            it = m.stmts_.erase(it);
          } else {
            ++it;
          }
        }
      }
      int rc = sqlite3_close(d.db);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(d.db)));
      m.dbs_.erase(id);
      return jsi::Value::undefined();
    });

    def("exec", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Database& d = m.database(rt, a[0]);
      std::string sql = a[1].asString(rt).utf8(rt);
      char* error = nullptr;
      int rc = sqlite3_exec(d.db, sql.c_str(), nullptr, nullptr, &error);
      if (rc != SQLITE_OK) {
        std::string message = errorText(rc, error ? error : sqlite3_errmsg(d.db));
        sqlite3_free(error);
        throw jsi::JSError(rt, message);
      }
      return jsi::Value::undefined();
    });

    def("prepare", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      int dbId = int(a[0].asNumber());
      Database& d = m.database(rt, a[0]);
      std::string sql = a[1].asString(rt).utf8(rt);
      sqlite3_stmt* stmt = nullptr;
      int rc = sqlite3_prepare_v2(d.db, sql.c_str(), int(sql.size()), &stmt, nullptr);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(d.db)));
      int id = m.next_++;
      m.stmts_[id] = {stmt, dbId};
      return id;
    });

    def("run", 4, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Statement& s = m.statement(rt, a[0]);
      sqlite3* db = m.database(rt, jsi::Value(s.db)).db;
      bool asArray = a[3].isBool() && a[3].getBool();
      sqlite3_reset(s.stmt);
      sqlite3_clear_bindings(s.stmt);
      for (int k = 1; k <= 2; k++) {
        if (!a[k].isObject()) continue;
        jsi::Object params = a[k].getObject(rt);
        jsi::Array names = params.getPropertyNames(rt);
        for (size_t i = 0, n = names.size(rt); i < n; i++) {
          jsi::Value name = names.getValueAtIndex(rt, i);
          std::string key = name.isNumber() ? std::to_string(int64_t(name.getNumber())) : name.asString(rt).utf8(rt);
          int index;
          if (asArray) {
            char* end = nullptr;
            long at = std::strtol(key.c_str(), &end, 10);
            if (key.empty() || *end) throw jsi::JSError(rt, "Invalid bind parameter");
            index = int(at) + 1;
          } else {
            index = sqlite3_bind_parameter_index(s.stmt, key.c_str());
          }
          if (index > 0) bind(rt, s.stmt, index, params.getProperty(rt, key.c_str()));
        }
      }
      int rc = sqlite3_step(s.stmt);
      if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        // a step that failed with SQLITE_BUSY leaves the statement running: every later COMMIT
        // would fail until it is reset (expo-sqlite does the same)
        std::string message = errorText(rc, sqlite3_errmsg(db));
        if ((rc & 0xff) == SQLITE_BUSY) sqlite3_reset(s.stmt);
        throw jsi::JSError(rt, message);
      }
      jsi::Object result(rt);
      result.setProperty(rt, "lastInsertRowId", double(sqlite3_last_insert_rowid(db)));
      result.setProperty(rt, "changes", double(sqlite3_changes(db)));
      result.setProperty(rt, "firstRowValues", rc == SQLITE_ROW ? row(rt, s.stmt) : jsi::Value(jsi::Array(rt, 0)));
      return result;
    });

    def("step", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Statement& s = m.statement(rt, a[0]);
      int rc = sqlite3_step(s.stmt);
      if (rc == SQLITE_ROW) return row(rt, s.stmt);
      if (rc != SQLITE_DONE) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(m.database(rt, jsi::Value(s.db)).db)));
      return jsi::Value::null();
    });

    def("all", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Statement& s = m.statement(rt, a[0]);
      std::vector<jsi::Value> rows;
      for (;;) {
        int rc = sqlite3_step(s.stmt);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_ROW) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(m.database(rt, jsi::Value(s.db)).db)));
        rows.push_back(row(rt, s.stmt));
      }
      jsi::Array out(rt, rows.size());
      for (size_t i = 0; i < rows.size(); i++) out.setValueAtIndex(rt, i, std::move(rows[i]));
      return out;
    });

    def("reset", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Statement& s = m.statement(rt, a[0]);
      int rc = sqlite3_reset(s.stmt);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(m.database(rt, jsi::Value(s.db)).db)));
      return jsi::Value::undefined();
    });

    def("finalize", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      int id = int(a[0].asNumber());
      Statement s = m.statement(rt, a[0]);
      sqlite3* db = m.database(rt, jsi::Value(s.db)).db;
      int rc = sqlite3_finalize(s.stmt); // the statement is gone even when this reports an earlier error
      m.stmts_.erase(id);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(db)));
      return jsi::Value::undefined();
    });

    def("columnNames", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Statement& s = m.statement(rt, a[0]);
      int n = sqlite3_column_count(s.stmt);
      jsi::Array names(rt, size_t(n));
      for (int i = 0; i < n; i++) {
        const char* name = sqlite3_column_name(s.stmt, i);
        names.setValueAtIndex(rt, size_t(i), jsi::String::createFromUtf8(rt, name ? name : ""));
      }
      return names;
    });

    def("inTransaction", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      return sqlite3_get_autocommit(m.database(rt, a[0]).db) == 0;
    });

    def("interrupt", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      sqlite3_interrupt(m.database(rt, a[0]).db);
      return jsi::Value::undefined();
    });

    def("filename", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      std::string schema = a[1].isString() ? a[1].getString(rt).utf8(rt) : "main";
      const char* name = sqlite3_db_filename(m.database(rt, a[0]).db, schema.c_str());
      return jsi::String::createFromUtf8(rt, name ? name : "");
    });

    def("serialize", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Database& d = m.database(rt, a[0]);
      std::string schema = a[1].isString() ? a[1].getString(rt).utf8(rt) : "main";
      sqlite3_int64 size = 0;
      unsigned char* data = sqlite3_serialize(d.db, schema.c_str(), &size, 0);
      if (!data) {
        if (sqlite3_errcode(d.db) != SQLITE_OK) throw jsi::JSError(rt, errorText(sqlite3_errcode(d.db), sqlite3_errmsg(d.db)));
        return arrayBuffer(rt, nullptr, 0); // an empty database
      }
      jsi::Value out = arrayBuffer(rt, data, size_t(size));
      sqlite3_free(data);
      return out;
    });

    def("backup", 4, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      sqlite3* dest = m.database(rt, a[0]).db;
      sqlite3* source = m.database(rt, a[2]).db;
      std::string destSchema = a[1].asString(rt).utf8(rt), sourceSchema = a[3].asString(rt).utf8(rt);
      sqlite3_backup* backup = sqlite3_backup_init(dest, destSchema.c_str(), source, sourceSchema.c_str());
      if (!backup) throw jsi::JSError(rt, errorText(sqlite3_errcode(dest), sqlite3_errmsg(dest)));
      sqlite3_backup_step(backup, -1);
      int rc = sqlite3_backup_finish(backup);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(dest)));
      return jsi::Value::undefined();
    });

    def("loadExtension", 3, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      sqlite3* db = m.database(rt, a[0]).db;
      std::string path = a[1].asString(rt).utf8(rt);
      std::string entry = a[2].isString() ? a[2].getString(rt).utf8(rt) : "";
      sqlite3_enable_load_extension(db, 1);
      char* error = nullptr;
      int rc = sqlite3_load_extension(db, path.c_str(), entry.empty() ? nullptr : entry.c_str(), &error);
      if (rc != SQLITE_OK) {
        std::string message = errorText(rc, error ? error : sqlite3_errmsg(db));
        sqlite3_free(error);
        throw jsi::JSError(rt, message);
      }
      return jsi::Value::undefined();
    });

    def("watch", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Database& d = m.database(rt, a[0]);
      sqlite3_update_hook(d.db, [](void* context, int op, const char* schema, const char* table, sqlite3_int64 row) {
        auto& changes = static_cast<Database*>(context)->changes;
        if (changes.size() < kMaxChanges) changes.push_back({schema ? schema : "", table ? table : "", op, row});
      }, &d);
      return jsi::Value::undefined();
    });

    def("changes", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Database& d = m.database(rt, a[0]);
      std::vector<Change> changes;
      changes.swap(d.changes);
      jsi::Array out(rt, changes.size());
      for (size_t i = 0; i < changes.size(); i++) {
        const Change& c = changes[i];
        const char* file = sqlite3_db_filename(d.db, c.schema.c_str());
        jsi::Object e(rt);
        e.setProperty(rt, "databaseName", jsi::String::createFromUtf8(rt, c.schema));
        e.setProperty(rt, "databaseFilePath", jsi::String::createFromUtf8(rt, file ? file : ""));
        e.setProperty(rt, "tableName", jsi::String::createFromUtf8(rt, c.table));
        e.setProperty(rt, "rowId", double(c.row));
        e.setProperty(rt, "typeId", jsi::String::createFromAscii(rt,
            c.op == SQLITE_INSERT ? "insert" : c.op == SQLITE_DELETE ? "delete" : c.op == SQLITE_UPDATE ? "update" : "unknown"));
        out.setValueAtIndex(rt, i, std::move(e));
      }
      return out;
    });

    def("sessionCreate", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      int dbId = int(a[0].asNumber());
      sqlite3* db = m.database(rt, a[0]).db;
      std::string schema = a[1].isString() ? a[1].getString(rt).utf8(rt) : "main";
      sqlite3_session* session = nullptr;
      int rc = sqlite3session_create(db, schema.c_str(), &session);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(db)));
      int id = m.next_++;
      m.sessions_[id] = {session, dbId};
      return id;
    });

    def("sessionAttach", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Session& s = m.session(rt, a[0]);
      std::string table = a[1].isString() ? a[1].getString(rt).utf8(rt) : "";
      int rc = sqlite3session_attach(s.session, a[1].isString() ? table.c_str() : nullptr);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, nullptr));
      return jsi::Value::undefined();
    });

    def("sessionEnable", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      sqlite3session_enable(m.session(rt, a[0]).session, a[1].isBool() && a[1].getBool() ? 1 : 0);
      return jsi::Value::undefined();
    });

    def("sessionClose", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      int id = int(a[0].asNumber());
      sqlite3session_delete(m.session(rt, a[0]).session);
      m.sessions_.erase(id);
      return jsi::Value::undefined();
    });

    def("sessionChangeset", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      Session& s = m.session(rt, a[0]);
      int size = 0;
      void* data = nullptr;
      int rc = sqlite3session_changeset(s.session, &size, &data);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, nullptr));
      if (a[1].isBool() && a[1].getBool()) {
        int invertedSize = 0;
        void* inverted = nullptr;
        rc = sqlite3changeset_invert(size, data, &invertedSize, &inverted);
        sqlite3_free(data);
        if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, nullptr));
        size = invertedSize;
        data = inverted;
      }
      jsi::Value out = arrayBuffer(rt, data, size_t(size));
      sqlite3_free(data);
      return out;
    });

    def("applyChangeset", 2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      sqlite3* db = m.database(rt, a[0]).db;
      auto [data, size] = bytes(rt, a[1]);
      // on a conflict the changeset's row wins (expo-sqlite does the same)
      int rc = sqlite3changeset_apply(db, int(size), const_cast<uint8_t*>(data), nullptr,
          [](void*, int, sqlite3_changeset_iter*) { return SQLITE_CHANGESET_REPLACE; }, nullptr);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, sqlite3_errmsg(db)));
      return jsi::Value::undefined();
    });

    def("invertChangeset", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      [[maybe_unused]] auto& m = static_cast<SQLiteModule&>(tm);
      Args a{args, count};
      auto [data, size] = bytes(rt, a[0]);
      int invertedSize = 0;
      void* inverted = nullptr;
      int rc = sqlite3changeset_invert(int(size), const_cast<uint8_t*>(data), &invertedSize, &inverted);
      if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, nullptr));
      jsi::Value out = arrayBuffer(rt, inverted, size_t(invertedSize));
      sqlite3_free(inverted);
      return out;
    });
  }

  ~SQLiteModule() override { // the JS runtime is going (a reload): close what it left open
    for (auto& [id, s] : sessions_) sqlite3session_delete(s.session);
    for (auto& [id, s] : stmts_) sqlite3_finalize(s.stmt);
    for (auto& [id, d] : dbs_) sqlite3_close_v2(d->db);
  }

 private:
  using Method = jsi::Value (*)(jsi::Runtime&, TurboModule&, const jsi::Value*, size_t);
  void def(const char* name, size_t argc, Method method) { methodMap_[name] = MethodMetadata{argc, method}; }

  // the arguments; a missing one reads as undefined
  struct Args {
    const jsi::Value* values;
    size_t count;
    jsi::Value missing;
    const jsi::Value& operator[](size_t i) const { return i < count ? values[i] : missing; }
  };

  Database& database(jsi::Runtime& rt, const jsi::Value& id) {
    auto it = id.isNumber() ? dbs_.find(int(id.getNumber())) : dbs_.end();
    if (it == dbs_.end()) throw jsi::JSError(rt, "Access to closed resource");
    return *it->second;
  }
  Statement& statement(jsi::Runtime& rt, const jsi::Value& id) {
    auto it = id.isNumber() ? stmts_.find(int(id.getNumber())) : stmts_.end();
    if (it == stmts_.end()) throw jsi::JSError(rt, "Access to closed resource");
    return it->second;
  }
  Session& session(jsi::Runtime& rt, const jsi::Value& id) {
    auto it = id.isNumber() ? sessions_.find(int(id.getNumber())) : sessions_.end();
    if (it == sessions_.end()) throw jsi::JSError(rt, "Access to closed resource");
    return it->second;
  }

  // an ArrayBuffer or a typed array's bytes
  static std::pair<const uint8_t*, size_t> bytes(jsi::Runtime& rt, const jsi::Value& v) {
    if (!v.isObject()) throw jsi::JSError(rt, "Invalid arguments: expected an ArrayBuffer or a Uint8Array");
    jsi::Object o = v.getObject(rt);
    if (o.isArrayBuffer(rt)) {
      jsi::ArrayBuffer b = o.getArrayBuffer(rt);
      return {b.data(rt), b.size(rt)};
    }
    jsi::Value buffer = o.getProperty(rt, "buffer");
    if (!buffer.isObject() || !buffer.getObject(rt).isArrayBuffer(rt))
      throw jsi::JSError(rt, "Invalid arguments: expected an ArrayBuffer or a Uint8Array");
    jsi::ArrayBuffer b = buffer.getObject(rt).getArrayBuffer(rt);
    size_t offset = size_t(o.getProperty(rt, "byteOffset").asNumber());
    size_t length = size_t(o.getProperty(rt, "byteLength").asNumber());
    if (offset + length > b.size(rt)) throw jsi::JSError(rt, "Invalid arguments: out of range");
    return {b.data(rt) + offset, length};
  }

  static jsi::Value arrayBuffer(jsi::Runtime& rt, const void* data, size_t size) {
    jsi::Object buffer = rt.global().getPropertyAsFunction(rt, "ArrayBuffer").callAsConstructor(rt, double(size)).getObject(rt);
    if (size) std::memcpy(buffer.getArrayBuffer(rt).data(rt), data, size);
    return buffer;
  }

  static void bind(jsi::Runtime& rt, sqlite3_stmt* stmt, int index, const jsi::Value& v) {
    int rc;
    if (v.isNull() || v.isUndefined()) {
      rc = sqlite3_bind_null(stmt, index);
    } else if (v.isBool()) {
      rc = sqlite3_bind_int(stmt, index, v.getBool() ? 1 : 0);
    } else if (v.isNumber()) {
      // JS numbers are doubles: a whole one binds as an INTEGER (expo-sqlite does the same)
      double x = v.getNumber();
      if (std::trunc(x) == x && x >= -9223372036854775808.0 && x < 9223372036854775808.0)
        rc = sqlite3_bind_int64(stmt, index, sqlite3_int64(x));
      else
        rc = sqlite3_bind_double(stmt, index, x);
    } else if (v.isString()) {
      std::string s = v.getString(rt).utf8(rt);
      rc = sqlite3_bind_text(stmt, index, s.data(), int(s.size()), SQLITE_TRANSIENT);
    } else if (v.isObject()) {
      auto [data, size] = bytes(rt, v);
      rc = sqlite3_bind_blob(stmt, index, size ? data : reinterpret_cast<const uint8_t*>(""), int(size), SQLITE_TRANSIENT);
    } else {
      throw jsi::JSError(rt, "Invalid bind parameter");
    }
    if (rc != SQLITE_OK) throw jsi::JSError(rt, errorText(rc, nullptr));
  }

  static jsi::Value row(jsi::Runtime& rt, sqlite3_stmt* stmt) {
    int n = sqlite3_column_count(stmt);
    jsi::Array values(rt, size_t(n));
    for (int i = 0; i < n; i++) {
      jsi::Value v;
      switch (sqlite3_column_type(stmt, i)) {
        case SQLITE_INTEGER: v = double(sqlite3_column_int64(stmt, i)); break;
        case SQLITE_FLOAT: v = sqlite3_column_double(stmt, i); break;
        case SQLITE_TEXT: {
          const unsigned char* text = sqlite3_column_text(stmt, i);
          v = jsi::String::createFromUtf8(rt, text ? text : reinterpret_cast<const uint8_t*>(""), size_t(sqlite3_column_bytes(stmt, i)));
          break;
        }
        case SQLITE_BLOB: {
          const void* data = sqlite3_column_blob(stmt, i);
          jsi::Value buffer = arrayBuffer(rt, data, size_t(sqlite3_column_bytes(stmt, i)));
          v = rt.global().getPropertyAsFunction(rt, "Uint8Array").callAsConstructor(rt, buffer);
          break;
        }
        default: v = jsi::Value::null(); break;
      }
      values.setValueAtIndex(rt, size_t(i), std::move(v));
    }
    return values;
  }

  std::map<int, std::unique_ptr<Database>> dbs_;
  std::map<int, Statement> stmts_;
  std::map<int, Session> sessions_;
  int next_ = 1;
};

} // namespace

RNW_NATIVE_MODULES({"WebOSSQLite", [](std::shared_ptr<react::CallInvoker> jsInvoker) -> std::shared_ptr<react::TurboModule> {
  return std::make_shared<SQLiteModule>(jsInvoker);
}})
