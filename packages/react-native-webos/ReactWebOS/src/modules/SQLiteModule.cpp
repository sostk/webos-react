// WebOSSQLite: expo-sqlite's native side (compat/expo-modules/ExpoSQLite.js builds expo-sqlite's
// NativeDatabase and NativeStatement on it): SQLite behind numbered handles, from the TV's own
// libsqlite3 through platform/SqliteBridge.cpp (which adds what the TV's version lacks).
//
// Every call below from exec to watch is also there as <name>Async, which returns a promise: the
// database's own thread runs it, so a long query doesn't hold up the app. A database's calls run
// one at a time in the order they were made; a synchronous one waits for those before it.
//
//   version() -> "3.x.y" (the TV's)          added() -> "json, sqrt, ..." (SQL functions added)
//   open(path, serialized?) -> db          interrupt(db): its running calls fail
//   exec(db, sql)                           prepare(db, sql) -> statement
//   close(db, finalizeStatements)
//   run(statement, params, blobParams, asArray) -> {lastInsertRowId, changes, firstRowValues}
//   step(statement) -> values | null        all(statement) -> [values]
//   reset(statement)    finalize(statement)    columnNames(statement) -> [name]
//   inTransaction(db) -> bool   filename(db, schema) -> path | ""
//   serialize(db, schema) -> ArrayBuffer    backup(dest, destSchema, source, sourceSchema)
//   loadExtension(db, path, entryPoint?)
//   watch(db): record the database's row changes; changes(db) -> [{databaseName,
//     databaseFilePath, tableName, rowId, typeId}] since the last call
//
// values: a row's columns: INTEGER and REAL as numbers, TEXT as strings, BLOB as Uint8Array, NULL.
// Errors are thrown as "Error code <n>: <SQLite's message>", as expo-sqlite's Android code words them.
// No sessions: no TV's SQLite has the session extension.
#include "SQLiteModule.h"

#include "../platform/SqliteBridge.h"

#include <ReactCommon/CallInvoker.h>
#include <ReactCommon/TurboModuleUtils.h>
#include <jsi/jsi.h>

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <tuple>
#include <variant>
#include <vector>

#include "sqlite3.h"

using namespace facebook;

namespace rnwebos {
namespace {

struct Change {
  std::string schema, file, table;
  int op;
  sqlite3_int64 row;
};

struct Error : std::runtime_error { // becomes a JS error
  using std::runtime_error::runtime_error;
};

constexpr size_t kMaxChanges = 100000; // recorded changes JS has not collected (it collects after each call)
// how long a call waits for another connection's lock. A synchronous one holds up JS, which the
// other connection may need to finish.
constexpr int kBusyAsyncMs = 5000, kBusySyncMs = 1000, kBusyStepMs = 10;

std::string errorText(int code, const char* message) {
  return "Error code " + std::to_string(code) + ": " + (message ? message : sqlite3_errstr(code));
}

// a value in SQLite, away from JS
using Bytes = std::vector<uint8_t>;
using Cell = std::variant<std::monostate, sqlite3_int64, double, std::string, Bytes>;
using Row = std::vector<Cell>;

struct Statement;
using ToJs = std::function<jsi::Value(jsi::Runtime&)>; // a call's result, made on the JS thread
using Work = std::function<ToJs()>;                     // a call, on any thread: no JS; throws Error

// A connection, and the thread that runs its asynchronous calls (started by the first). Only the JS
// thread submits calls, so when none is queued or running it can run one itself.
struct Database {
  std::mutex workLock; // held while a call runs; guards what follows
  sqlite3* db = nullptr;
  std::map<Statement*, std::weak_ptr<Statement>> statements;
  int busyMs = kBusySyncMs;

  std::mutex handleLock; // db is being closed, for interrupt()
  std::mutex changesLock;
  std::vector<Change> changes;
  std::atomic<bool> stopping{false};

  std::mutex queueLock;
  std::condition_variable wake;
  std::deque<std::function<void()>> queue;
  bool running = false;
  std::thread thread;

  sqlite3* open() const {
    if (!db) throw Error("Access to closed resource");
    return db;
  }

  bool idle() {
    std::lock_guard lock(queueLock);
    return queue.empty() && !running;
  }

  void submit(std::function<void()> job) {
    {
      std::lock_guard lock(queueLock);
      queue.push_back(std::move(job));
    }
    if (thread.joinable()) wake.notify_one();
    else thread = std::thread([this] { loop(); });
  }

  void loop() {
    std::unique_lock lock(queueLock);
    for (;;) {
      wake.wait(lock, [this] { return stopping || !queue.empty(); });
      if (stopping) return;
      auto job = std::move(queue.front());
      queue.pop_front();
      running = true;
      lock.unlock();
      job();
      job = nullptr;
      lock.lock();
      running = false;
    }
  }

  // ends the thread: on the JS thread, once
  void stop() {
    std::deque<std::function<void()>> left;
    {
      std::lock_guard lock(queueLock);
      stopping = true;
      left.swap(queue);
    }
    interrupt();
    wake.notify_one();
    if (thread.joinable()) thread.join();
  }

  void interrupt() {
    std::lock_guard lock(handleLock);
    if (db) sqlite3_interrupt(db);
  }
};

struct Statement {
  sqlite3_stmt* stmt = nullptr; // guarded by its database's workLock
  std::shared_ptr<Database> db;

  sqlite3_stmt* open() const {
    db->open();
    if (!stmt) throw Error("Access to closed resource");
    return stmt;
  }
};

[[noreturn]] void fail(int rc, sqlite3* db) { throw Error(errorText(rc, sqlite3_errmsg(db))); }

Row readRow(sqlite3_stmt* stmt) {
  int n = sqlite3_column_count(stmt);
  Row values;
  values.reserve(size_t(n));
  for (int i = 0; i < n; i++) {
    switch (sqlite3_column_type(stmt, i)) {
      case SQLITE_INTEGER: values.emplace_back(sqlite3_column_int64(stmt, i)); break;
      case SQLITE_FLOAT: values.emplace_back(sqlite3_column_double(stmt, i)); break;
      case SQLITE_TEXT: {
        auto* text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, i));
        values.emplace_back(text ? std::string(text, size_t(sqlite3_column_bytes(stmt, i))) : std::string());
        break;
      }
      case SQLITE_BLOB: {
        auto* data = static_cast<const uint8_t*>(sqlite3_column_blob(stmt, i));
        values.emplace_back(data ? Bytes(data, data + sqlite3_column_bytes(stmt, i)) : Bytes());
        break;
      }
      default: values.emplace_back(); break;
    }
  }
  return values;
}

void bind(sqlite3_stmt* stmt, int index, const Cell& v) {
  int rc;
  if (auto* i = std::get_if<sqlite3_int64>(&v)) rc = sqlite3_bind_int64(stmt, index, *i);
  else if (auto* d = std::get_if<double>(&v)) rc = sqlite3_bind_double(stmt, index, *d);
  else if (auto* s = std::get_if<std::string>(&v)) rc = sqlite3_bind_text(stmt, index, s->data(), int(s->size()), SQLITE_TRANSIENT);
  else if (auto* b = std::get_if<Bytes>(&v))
    rc = sqlite3_bind_blob(stmt, index, b->empty() ? reinterpret_cast<const uint8_t*>("") : b->data(), int(b->size()), SQLITE_TRANSIENT);
  else rc = sqlite3_bind_null(stmt, index);
  if (rc != SQLITE_OK) throw Error(errorText(rc, nullptr));
}

ToJs nothing() {
  return [](jsi::Runtime&) { return jsi::Value::undefined(); };
}

class SQLiteModule : public react::TurboModule {
 public:
  explicit SQLiteModule(std::shared_ptr<react::CallInvoker> jsInvoker) : TurboModule(kSQLiteModuleName, std::move(jsInvoker)) {
    def("added", 0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      return jsi::String::createFromUtf8(rt, sqlite::addedFunctions());
    });

    def("version", 0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      return jsi::String::createFromAscii(rt, sqlite3_libversion());
    });

    def("open", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      State& state = *static_cast<SQLiteModule&>(tm).state_;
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
      auto d = std::make_shared<Database>();
      d->db = db;
      sqlite3_busy_handler(db, [](void* context, int count) -> int {
        auto* d = static_cast<Database*>(context);
        if (d->stopping || count * kBusyStepMs >= d->busyMs) return 0;
        std::this_thread::sleep_for(std::chrono::milliseconds(kBusyStepMs));
        return 1;
      }, d.get());
      int id = state.next++;
      state.dbs[id] = std::move(d);
      return id;
    });

    def("interrupt", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      static_cast<SQLiteModule&>(tm).state_->database(rt, Args{args, count}[0])->interrupt();
      return jsi::Value::undefined();
    });

    def("changes", 1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      auto d = static_cast<SQLiteModule&>(tm).state_->database(rt, Args{args, count}[0]);
      std::vector<Change> changes;
      {
        std::lock_guard lock(d->changesLock);
        changes.swap(d->changes);
      }
      jsi::Array out(rt, changes.size());
      for (size_t i = 0; i < changes.size(); i++) {
        const Change& c = changes[i];
        jsi::Object e(rt);
        e.setProperty(rt, "databaseName", jsi::String::createFromUtf8(rt, c.schema));
        e.setProperty(rt, "databaseFilePath", jsi::String::createFromUtf8(rt, c.file));
        e.setProperty(rt, "tableName", jsi::String::createFromUtf8(rt, c.table));
        e.setProperty(rt, "rowId", double(c.row));
        e.setProperty(rt, "typeId", jsi::String::createFromAscii(rt,
            c.op == SQLITE_INSERT ? "insert" : c.op == SQLITE_DELETE ? "delete" : c.op == SQLITE_UPDATE ? "update" : "unknown"));
        out.setValueAtIndex(rt, i, std::move(e));
      }
      return out;
    });

    op<&SQLiteModule::close>("close", 2);
    op<&SQLiteModule::exec>("exec", 2);
    op<&SQLiteModule::prepare>("prepare", 2);
    op<&SQLiteModule::run>("run", 4);
    op<&SQLiteModule::step>("step", 1);
    op<&SQLiteModule::all>("all", 1);
    op<&SQLiteModule::reset>("reset", 1);
    op<&SQLiteModule::finalize>("finalize", 1);
    op<&SQLiteModule::columnNames>("columnNames", 1);
    op<&SQLiteModule::inTransaction>("inTransaction", 1);
    op<&SQLiteModule::filename>("filename", 2);
    op<&SQLiteModule::serialize>("serialize", 2);
    op<&SQLiteModule::backup>("backup", 4);
    op<&SQLiteModule::loadExtension>("loadExtension", 3);
    op<&SQLiteModule::watch>("watch", 1);
  }

  ~SQLiteModule() override { // the JS runtime is going (a reload): close what it left open
    for (auto& [id, d] : state_->dbs) d->stop();
    for (auto& [id, s] : state_->stmts) sqlite3_finalize(s->stmt);
    for (auto& [id, d] : state_->dbs) sqlite3_close_v2(d->db);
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

  // what the handles in JS stand for: the JS thread's
  struct State {
    std::map<int, std::shared_ptr<Database>> dbs;
    std::map<int, std::shared_ptr<Statement>> stmts;
    int next = 1;

    std::shared_ptr<Database> database(jsi::Runtime& rt, const jsi::Value& id) const {
      auto it = id.isNumber() ? dbs.find(int(id.getNumber())) : dbs.end();
      if (it == dbs.end()) throw jsi::JSError(rt, "Access to closed resource");
      return it->second;
    }
    std::shared_ptr<Statement> statement(jsi::Runtime& rt, const jsi::Value& id) const {
      auto it = id.isNumber() ? stmts.find(int(id.getNumber())) : stmts.end();
      if (it == stmts.end()) throw jsi::JSError(rt, "Access to closed resource");
      return it->second;
    }
  };
  // (for a call's result; not kept alive by a call, which another thread may be the last to drop)
  using StateRef = std::weak_ptr<State>;

  // --- calls: arguments read on the JS thread, then work for either thread
  struct Task {
    std::shared_ptr<Database> db;
    Work work;
    std::shared_ptr<Database> other; // locked too
  };
  using Plan = Task (*)(jsi::Runtime&, const std::shared_ptr<State>&, const Args&);

  static ToJs execute(const Task& t, bool async) {
    std::unique_lock lock(t.db->workLock, std::defer_lock);
    std::unique_lock<std::mutex> second;
    if (t.other && t.other != t.db) {
      second = std::unique_lock(t.other->workLock, std::defer_lock);
      std::lock(lock, second);
    } else {
      lock.lock();
    }
    t.db->busyMs = async ? kBusyAsyncMs : kBusySyncMs;
    return t.work();
  }

  template <Plan plan>
  void op(const char* name, size_t argc) {
    def(name, argc, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
      return runSync(rt, plan(rt, static_cast<SQLiteModule&>(tm).state_, Args{args, count}));
    });
    def((std::string(name) + "Async").c_str(), argc,
        [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t count) -> jsi::Value {
          auto& m = static_cast<SQLiteModule&>(tm);
          return runAsync(rt, m.jsInvoker_, plan(rt, m.state_, Args{args, count}));
        });
  }

  static jsi::Value runSync(jsi::Runtime& rt, Task task) {
    try {
      if (task.db->idle()) return execute(task, false)(rt);
      std::promise<ToJs> done;
      auto result = done.get_future();
      task.db->submit([&] {
        try {
          done.set_value(execute(task, false));
        } catch (...) {
          done.set_exception(std::current_exception());
        }
      });
      return result.get()(rt);
    } catch (const Error& e) {
      throw jsi::JSError(rt, e.what());
    }
  }

  static jsi::Value runAsync(jsi::Runtime& rt, const std::shared_ptr<react::CallInvoker>& invoker, Task task) {
    static const bool threads = sqlite3_threadsafe() != 0;
    return react::createPromiseAsJSIValue(rt, [invoker, task = std::move(task)](jsi::Runtime& rt, std::shared_ptr<react::Promise> promise) {
      // JS values: kept by the runtime's collection, held weakly here (a worker must not drop them)
      react::LongLivedObjectCollection::get(rt).add(promise);
      std::weak_ptr<react::Promise> weak = promise;
      auto job = [invoker, task, weak] {
        ToJs result;
        std::string error;
        try {
          result = execute(task, true);
        } catch (const std::exception& e) {
          error = e.what();
          if (error.empty()) error = "unknown error";
        }
        invoker->invokeAsync([weak, result = std::move(result), error = std::move(error)](jsi::Runtime& rt) mutable {
          auto promise = weak.lock();
          if (!promise) return;
          jsi::Value value;
          if (error.empty()) {
            try {
              value = result(rt);
            } catch (const std::exception& e) {
              error = e.what();
            }
          }
          if (error.empty()) promise->resolve(value);
          else promise->reject(error);
          promise->allowRelease();
        });
      };
      if (threads) task.db->submit(std::move(job));
      else job();
    });
  }

  static Task close(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    int id = int(a[0].getNumber());
    bool finalizeAll = a[1].isBool() && a[1].getBool();
    return {d, [ref = StateRef(state), raw = d.get(), id, finalizeAll]() -> ToJs {
      Database& d = *raw;
      sqlite3* db = d.open();
      if (finalizeAll) {
        for (auto& [key, weak] : d.statements)
          if (auto s = weak.lock()) {
            sqlite3_finalize(s->stmt);
            s->stmt = nullptr;
          }
        d.statements.clear();
      }
      {
        std::lock_guard lock(d.handleLock);
        int rc = sqlite3_close(db);
        if (rc != SQLITE_OK) fail(rc, db);
        d.db = nullptr;
      }
      return [ref, id](jsi::Runtime&) -> jsi::Value {
        auto state = ref.lock();
        if (!state) return jsi::Value::undefined();
        auto it = state->dbs.find(id);
        if (it == state->dbs.end()) return jsi::Value::undefined();
        auto d = it->second;
        for (auto s = state->stmts.begin(); s != state->stmts.end();) s = s->second->db == d ? state->stmts.erase(s) : std::next(s);
        state->dbs.erase(it);
        rejectLeft(*d);
        return jsi::Value::undefined();
      };
    }, nullptr};
  }
  // calls made after a close that were still queued: they fail by themselves ("Access to closed
  // resource"), then the thread ends
  static void rejectLeft(Database& d) {
    while (!d.idle()) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    d.stop();
  }

  static Task exec(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get(), sql = a[1].asString(rt).utf8(rt)]() -> ToJs {
      sqlite3* db = raw->open();
      char* error = nullptr;
      int rc = sqlite3_exec(db, sql.c_str(), nullptr, nullptr, &error);
      if (rc != SQLITE_OK) {
        std::string message = errorText(rc, error ? error : sqlite3_errmsg(db));
        sqlite3_free(error);
        throw Error(message);
      }
      return nothing();
    }, nullptr};
  }

  static Task prepare(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [ref = StateRef(state), d, sql = a[1].asString(rt).utf8(rt)]() -> ToJs {
      auto s = std::make_shared<Statement>();
      s->db = d;
      int rc = sqlite3_prepare_v2(d->open(), sql.c_str(), int(sql.size()), &s->stmt, nullptr);
      if (rc != SQLITE_OK) fail(rc, d->db);
      d->statements[s.get()] = s;
      return [ref, s](jsi::Runtime&) -> jsi::Value {
        auto state = ref.lock();
        if (!state) return jsi::Value::undefined();
        int id = state->next++;
        state->stmts[id] = s;
        return id;
      };
    }, nullptr};
  }

  static Task run(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    bool asArray = a[3].isBool() && a[3].getBool();
    std::vector<std::tuple<std::string, int, Cell>> params; // by name, or by index
    for (size_t k = 1; k <= 2; k++) {
      if (!a[k].isObject()) continue;
      jsi::Object from = a[k].getObject(rt);
      jsi::Array names = from.getPropertyNames(rt);
      for (size_t i = 0, n = names.size(rt); i < n; i++) {
        jsi::Value name = names.getValueAtIndex(rt, i);
        std::string key = name.isNumber() ? std::to_string(int64_t(name.getNumber())) : name.asString(rt).utf8(rt);
        int index = 0;
        if (asArray) {
          char* end = nullptr;
          long at = std::strtol(key.c_str(), &end, 10);
          if (key.empty() || *end) throw jsi::JSError(rt, "Invalid bind parameter");
          index = int(at) + 1;
        }
        Cell value = cell(rt, from.getProperty(rt, key.c_str()));
        params.emplace_back(std::move(key), index, std::move(value));
      }
    }
    return {s->db, [s, asArray, params = std::move(params)]() -> ToJs {
      sqlite3_stmt* stmt = s->open();
      sqlite3* db = s->db->db;
      sqlite3_reset(stmt);
      sqlite3_clear_bindings(stmt);
      for (auto& [key, at, value] : params) {
        int index = asArray ? at : sqlite3_bind_parameter_index(stmt, key.c_str());
        if (index > 0) bind(stmt, index, value);
      }
      int rc = sqlite3_step(stmt);
      if (rc != SQLITE_ROW && rc != SQLITE_DONE) {
        // a step that failed with SQLITE_BUSY leaves the statement running: every later COMMIT
        // would fail until it is reset (expo-sqlite does the same)
        std::string message = errorText(rc, sqlite3_errmsg(db));
        if ((rc & 0xff) == SQLITE_BUSY) sqlite3_reset(stmt);
        throw Error(message);
      }
      return [id = sqlite3_last_insert_rowid(db), changes = sqlite3_changes(db),
              first = rc == SQLITE_ROW ? readRow(stmt) : Row()](jsi::Runtime& rt) -> jsi::Value {
        jsi::Object result(rt);
        result.setProperty(rt, "lastInsertRowId", double(id));
        result.setProperty(rt, "changes", double(changes));
        result.setProperty(rt, "firstRowValues", rowToJs(rt, first));
        return result;
      };
    }, nullptr};
  }

  static Task step(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    return {s->db, [s]() -> ToJs {
      int rc = sqlite3_step(s->open());
      if (rc == SQLITE_ROW) return [row = readRow(s->stmt)](jsi::Runtime& rt) { return rowToJs(rt, row); };
      if (rc != SQLITE_DONE) fail(rc, s->db->db);
      return [](jsi::Runtime&) { return jsi::Value::null(); };
    }, nullptr};
  }

  static Task all(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    return {s->db, [s]() -> ToJs {
      sqlite3_stmt* stmt = s->open();
      auto rows = std::make_shared<std::deque<Row>>();
      for (;;) {
        int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_ROW) fail(rc, s->db->db);
        rows->push_back(readRow(stmt));
      }
      return [rows](jsi::Runtime& rt) -> jsi::Value {
        jsi::Array out(rt, rows->size());
        for (size_t i = 0; !rows->empty(); i++) {
          out.setValueAtIndex(rt, i, rowToJs(rt, rows->front()));
          rows->pop_front(); // (not two copies of a big result at the end)
        }
        return out;
      };
    }, nullptr};
  }

  static Task reset(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    return {s->db, [s]() -> ToJs {
      int rc = sqlite3_reset(s->open());
      if (rc != SQLITE_OK) fail(rc, s->db->db);
      return nothing();
    }, nullptr};
  }

  static Task finalize(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    state->stmts.erase(int(a[0].getNumber()));
    return {s->db, [s]() -> ToJs {
      int rc = sqlite3_finalize(s->open()); // the statement is gone even when this reports an earlier error
      s->stmt = nullptr;
      s->db->statements.erase(s.get());
      if (rc != SQLITE_OK) fail(rc, s->db->db);
      return nothing();
    }, nullptr};
  }

  static Task columnNames(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto s = state->statement(rt, a[0]);
    return {s->db, [s]() -> ToJs {
      sqlite3_stmt* stmt = s->open();
      std::vector<std::string> names;
      for (int i = 0, n = sqlite3_column_count(stmt); i < n; i++) {
        const char* name = sqlite3_column_name(stmt, i);
        names.emplace_back(name ? name : "");
      }
      return [names = std::move(names)](jsi::Runtime& rt) -> jsi::Value {
        jsi::Array out(rt, names.size());
        for (size_t i = 0; i < names.size(); i++) out.setValueAtIndex(rt, i, jsi::String::createFromUtf8(rt, names[i]));
        return out;
      };
    }, nullptr};
  }

  static Task inTransaction(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get()]() -> ToJs {
      return [in = sqlite3_get_autocommit(raw->open()) == 0](jsi::Runtime&) { return jsi::Value(in); };
    }, nullptr};
  }

  static Task filename(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get(), schema = schemaOf(rt, a[1])]() -> ToJs {
      const char* name = sqlite3_db_filename(raw->open(), schema.c_str());
      return [name = std::string(name ? name : "")](jsi::Runtime& rt) -> jsi::Value { return jsi::String::createFromUtf8(rt, name); };
    }, nullptr};
  }

  static Task serialize(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get(), schema = schemaOf(rt, a[1])]() -> ToJs {
      sqlite3* db = raw->open();
      sqlite3_int64 size = 0;
      unsigned char* data = sqlite3_serialize(db, schema.c_str(), &size, 0);
      if (!data) {
        if (size < 0) // the emulation (platform/SqliteBridge.cpp) failed
          throw Error(errorText(SQLITE_ERROR, ("could not serialize database '" + schema + "'").c_str()));
        if (sqlite3_errcode(db) != SQLITE_OK) fail(sqlite3_errcode(db), db);
        return [](jsi::Runtime& rt) { return arrayBuffer(rt, nullptr, 0); }; // an empty database
      }
      std::shared_ptr<unsigned char> owned(data, [](unsigned char* p) { sqlite3_free(p); });
      return [owned, size](jsi::Runtime& rt) { return arrayBuffer(rt, owned.get(), size_t(size)); };
    }, nullptr};
  }

  static Task backup(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto dest = state->database(rt, a[0]), source = state->database(rt, a[2]);
    return {dest, [dest = dest.get(), source, destSchema = a[1].asString(rt).utf8(rt), sourceSchema = a[3].asString(rt).utf8(rt)]() -> ToJs {
      sqlite3* db = dest->open();
      sqlite3_backup* backup = sqlite3_backup_init(db, destSchema.c_str(), source->open(), sourceSchema.c_str());
      if (!backup) fail(sqlite3_errcode(db), db);
      sqlite3_backup_step(backup, -1);
      int rc = sqlite3_backup_finish(backup);
      if (rc != SQLITE_OK) fail(rc, db);
      return nothing();
    }, source};
  }

  static Task loadExtension(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get(), path = a[1].asString(rt).utf8(rt), entry = a[2].isString() ? a[2].getString(rt).utf8(rt) : std::string()]() -> ToJs {
      sqlite3* db = raw->open();
      sqlite3_enable_load_extension(db, 1);
      char* error = nullptr;
      int rc = sqlite3_load_extension(db, path.c_str(), entry.empty() ? nullptr : entry.c_str(), &error);
      if (rc != SQLITE_OK) {
        std::string message = errorText(rc, error ? error : sqlite3_errmsg(db));
        sqlite3_free(error);
        throw Error(message);
      }
      return nothing();
    }, nullptr};
  }

  static Task watch(jsi::Runtime& rt, const std::shared_ptr<State>& state, const Args& a) {
    auto d = state->database(rt, a[0]);
    return {d, [raw = d.get()]() -> ToJs {
      sqlite3_update_hook(raw->open(), [](void* context, int op, const char* schema, const char* table, sqlite3_int64 row) {
        auto& d = *static_cast<Database*>(context);
        const char* file = schema ? sqlite3_db_filename(d.db, schema) : nullptr;
        std::lock_guard lock(d.changesLock);
        if (d.changes.size() < kMaxChanges) d.changes.push_back({schema ? schema : "", file ? file : "", table ? table : "", op, row});
      }, raw);
      return nothing();
    }, nullptr};
  }

  // --- JS values
  static std::string schemaOf(jsi::Runtime& rt, const jsi::Value& v) { return v.isString() ? v.getString(rt).utf8(rt) : "main"; }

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

  static Cell cell(jsi::Runtime& rt, const jsi::Value& v) {
    if (v.isNull() || v.isUndefined()) return {};
    if (v.isBool()) return sqlite3_int64(v.getBool() ? 1 : 0);
    if (v.isNumber()) {
      // JS numbers are doubles: a whole one binds as an INTEGER (expo-sqlite does the same)
      double x = v.getNumber();
      if (std::trunc(x) == x && x >= -9223372036854775808.0 && x < 9223372036854775808.0) return sqlite3_int64(x);
      return x;
    }
    if (v.isString()) return v.getString(rt).utf8(rt);
    if (v.isObject()) {
      auto [data, size] = bytes(rt, v);
      return Bytes(data, data + size);
    }
    throw jsi::JSError(rt, "Invalid bind parameter");
  }

  static jsi::Value rowToJs(jsi::Runtime& rt, const Row& row) {
    jsi::Array values(rt, row.size());
    for (size_t i = 0; i < row.size(); i++) {
      const Cell& c = row[i];
      jsi::Value v = jsi::Value::null();
      if (auto* n = std::get_if<sqlite3_int64>(&c)) v = double(*n);
      else if (auto* d = std::get_if<double>(&c)) v = *d;
      else if (auto* s = std::get_if<std::string>(&c)) v = jsi::String::createFromUtf8(rt, *s);
      else if (auto* b = std::get_if<Bytes>(&c))
        v = rt.global().getPropertyAsFunction(rt, "Uint8Array").callAsConstructor(rt, arrayBuffer(rt, b->data(), b->size()));
      values.setValueAtIndex(rt, i, std::move(v));
    }
    return values;
  }

  std::shared_ptr<State> state_ = std::make_shared<State>();
};

} // namespace

std::shared_ptr<react::TurboModule> createSQLiteModule(std::shared_ptr<react::CallInvoker> jsInvoker) {
  return std::make_shared<SQLiteModule>(std::move(jsInvoker));
}

} // namespace rnwebos
