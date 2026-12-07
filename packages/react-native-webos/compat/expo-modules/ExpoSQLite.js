// expo-sqlite's native module ('ExpoSQLite') on webOS: NativeDatabase and NativeStatement over
// the runtime's WebOSSQLite (ReactWebOS/src/modules/SQLiteModule.cpp), which uses the TV's own
// SQLite: 3.7.15 on webOS 1-2 up to 3.45 on webOS 26. The runtime adds the SQL functions the TV's
// version lacks (JSON, math, iif, concat, printf/format, ...: platform/SqliteBridge.cpp) and
// serializes through the backup API where the TV can't; SQL syntax newer than the TV's version
// (UPSERT, RETURNING, window functions, ->>) is not there. expo-sqlite's own JS (openDatabaseSync/
// Async, SQLiteProvider, useSQLiteContext, the kv-store, Drizzle's driver) runs unchanged on top.
//
// Differences from iOS and Android: no sessions (no TV's SQLite has the extension: the session
// methods throw); opening a database is always synchronous. The other async methods run on the
// database's own thread, in the order they were called. A call waits up to 5 s (a sync one 1 s) for
// another connection's lock on the file, then fails with "database is locked".
import {TurboModuleRegistry} from 'react-native';
import {directories, dirname, fs, toPath, unavailable} from './common';

const N = TurboModuleRegistry.get('WebOSSQLite');

// SQLite's errors as expo-sqlite's: code ERR_INTERNAL_SQLITE_ERROR
function native() {
  if (!N) {
    const e = new Error('expo-sqlite: this react-native-webos runtime has no WebOSSQLite module (update react-native-webos)');
    e.code = 'ERR_UNAVAILABLE';
    throw e;
  }
  return N;
}
function errorOf(e) {
  const message = String(e?.message ?? e).replace(/^Exception in HostFunction: /, '').split('\n')[0];
  const error = new Error(message);
  if (/^Error code /.test(message)) error.code = 'ERR_INTERNAL_SQLITE_ERROR';
  return error;
}
function call(fn, ...args) {
  const module = native();
  try {
    return module[fn](...args);
  } catch (e) {
    throw errorOf(e);
  }
}
// on the database's thread
async function callAsync(fn, ...args) {
  const module = native();
  try {
    return await module[`${fn}Async`](...args);
  } catch (e) {
    throw errorOf(e);
  }
}

const pathOf = databasePath => (databasePath === ':memory:' ? databasePath : toPath(databasePath));

export default function create() {
  const {NativeModule, SharedObject} = globalThis.expo;
  const module = new NativeModule();
  module.__expo_module_name__ = 'ExpoSQLite';

  // open connections: one per file and options, shared by the NativeDatabases that open it
  // (expo-sqlite does the same, so a fast refresh keeps an in-memory database)
  const connections = [];
  const watched = new Set();
  const pending = [];

  // the row changes of a database opened with enableChangeListener, as 'onDatabaseChange' events,
  // after the call that made them (expo-sqlite sends them later and in order, too)
  const collect = connection => {
    if (connection.closed || !watched.has(connection.id)) return;
    const changes = call('changes', connection.id);
    if (!changes.length) return;
    if (!pending.length) setTimeout(() => {
      for (const event of pending.splice(0)) module.emit('onDatabaseChange', event);
    }, 0);
    pending.push(...changes);
  };

  const ensureParent = path => {
    if (path === ':memory:') return;
    const dir = dirname(path);
    if (!fs().info(dir).exists) fs().makeDirectory(dir, true);
  };

  const sameOptions = (a, b) => !!a.enableChangeListener === !!b.enableChangeListener &&
    (a.finalizeUnusedStatementsBeforeClosing ?? true) === (b.finalizeUnusedStatementsBeforeClosing ?? true);

  function openConnection(databasePath, options, serializedData) {
    if (serializedData == null && !options.useNewConnection) {
      const open = connections.find(c => c.path === databasePath && !c.closing && !c.options.useNewConnection && sameOptions(c.options, options));
      if (open) {
        open.refs++;
        return open;
      }
    }
    const path = pathOf(databasePath);
    let id;
    if (serializedData != null) id = call('open', ':memory:', serializedData);
    else {
      ensureParent(path);
      id = call('open', path);
    }
    const connection = {id, path: databasePath, options, refs: 1, closed: false};
    connections.push(connection);
    return connection;
  }

  // a connection's last user closes it: `close` calls the runtime, now or in time
  const closed = connection => {
    connection.closed = true;
    watched.delete(connection.id);
    connections.splice(connections.indexOf(connection), 1);
  };
  const stillOpen = connection => { // the caller may finalize its statements and close again
    connection.closing = false;
    connection.refs++;
  };
  function lastUser(connection) {
    if (--connection.refs > 0) return false;
    connection.closing = true;
    return true;
  }
  const closeArgs = c => [c.id, c.options.finalizeUnusedStatementsBeforeClosing ?? true];
  function closeConnection(connection) {
    if (!lastUser(connection)) return;
    try {
      call('close', ...closeArgs(connection));
    } catch (e) {
      stillOpen(connection);
      throw e;
    }
    closed(connection);
  }
  async function closeConnectionAsync(connection) {
    if (!lastUser(connection)) return;
    try {
      await callAsync('close', ...closeArgs(connection));
    } catch (e) {
      stillOpen(connection);
      throw e;
    }
    closed(connection);
  }

  const live = database => {
    const c = database?._connection;
    if (!c || c.closed || c.closing || database._closed) throw new Error('Access to closed resource');
    return c;
  };

  class NativeDatabase extends SharedObject {
    constructor(databasePath, options, serializedData) {
      super();
      this.databasePath = databasePath;
      this._connection = openConnection(databasePath, options ?? {}, serializedData);
      this._closed = false;
    }
    initSync() {
      const c = live(this);
      if (c.options.enableChangeListener && !watched.has(c.id)) {
        call('watch', c.id);
        watched.add(c.id);
      }
    }
    isInTransactionSync() { return call('inTransaction', live(this).id); }
    closeSync() {
      closeConnection(live(this));
      this._closed = true;
    }
    interruptSync() { call('interrupt', live(this).id); }
    execSync(source) {
      const c = live(this);
      try {
        call('exec', c.id, String(source));
      } finally {
        collect(c);
      }
    }
    serializeSync(databaseName) { return call('serialize', live(this).id, databaseName ?? 'main'); }
    prepareSync(nativeStatement, source) {
      const c = live(this);
      if (nativeStatement._finalized) throw new Error('Access to closed resource');
      nativeStatement._id = call('prepare', c.id, String(source));
      nativeStatement._connection = c;
      return nativeStatement;
    }
    createSessionSync() { throw unavailable('ExpoSQLite', 'createSession (the TV\'s SQLite has no session extension)'); }
    loadExtensionSync(libPath, entryPoint) { call('loadExtension', live(this).id, toPath(libPath), entryPoint ?? null); }

    async initAsync() { return this.initSync(); }
    async isInTransactionAsync() { return callAsync('inTransaction', live(this).id); }
    async closeAsync() {
      const c = live(this);
      this._closed = true;
      try {
        await closeConnectionAsync(c);
      } catch (e) {
        this._closed = false;
        throw e;
      }
    }
    async execAsync(source) {
      const c = live(this);
      try {
        await callAsync('exec', c.id, String(source));
      } finally {
        collect(c);
      }
    }
    async serializeAsync(databaseName) { return callAsync('serialize', live(this).id, databaseName ?? 'main'); }
    async prepareAsync(nativeStatement, source) {
      const c = live(this);
      if (nativeStatement._finalized) throw new Error('Access to closed resource');
      nativeStatement._id = await callAsync('prepare', c.id, String(source));
      nativeStatement._connection = c;
      return nativeStatement;
    }
    async createSessionAsync(nativeSession, dbName) { return this.createSessionSync(nativeSession, dbName); }
    async loadExtensionAsync(libPath, entryPoint) { return callAsync('loadExtension', live(this).id, toPath(libPath), entryPoint ?? null); }
  }

  class NativeStatement extends SharedObject {
    _check(database) {
      if (this._finalized || this._id == null) throw new Error('Access to closed resource');
      const c = live(database);
      if (this._connection.closed) throw new Error('Access to closed resource');
      return c;
    }
    runSync(database, bindParams, bindBlobParams, shouldPassAsArray) {
      const c = this._check(database);
      try {
        return call('run', this._id, bindParams ?? {}, bindBlobParams ?? {}, !!shouldPassAsArray);
      } finally {
        collect(c);
      }
    }
    stepSync(database) {
      const c = this._check(database);
      try {
        return call('step', this._id);
      } finally {
        collect(c);
      }
    }
    getAllSync(database) {
      const c = this._check(database);
      try {
        return call('all', this._id);
      } finally {
        collect(c);
      }
    }
    resetSync(database) { this._check(database); call('reset', this._id); }
    getColumnNamesSync() {
      if (this._finalized || this._id == null) throw new Error('Access to closed resource');
      return call('columnNames', this._id);
    }
    finalizeSync(database) {
      this._check(database);
      this._finalized = true;
      call('finalize', this._id);
    }

    async runAsync(database, bindParams, bindBlobParams, shouldPassAsArray) {
      const c = this._check(database);
      try {
        return await callAsync('run', this._id, bindParams ?? {}, bindBlobParams ?? {}, !!shouldPassAsArray);
      } finally {
        collect(c);
      }
    }
    async stepAsync(database) {
      const c = this._check(database);
      try {
        return await callAsync('step', this._id);
      } finally {
        collect(c);
      }
    }
    async getAllAsync(database) {
      const c = this._check(database);
      try {
        return await callAsync('all', this._id);
      } finally {
        collect(c);
      }
    }
    async resetAsync(database) { this._check(database); await callAsync('reset', this._id); }
    async getColumnNamesAsync() {
      if (this._finalized || this._id == null) throw new Error('Access to closed resource');
      return callAsync('columnNames', this._id);
    }
    async finalizeAsync(database) {
      this._check(database);
      this._finalized = true;
      await callAsync('finalize', this._id);
    }
  }

  // no TV's SQLite has the session extension: createSessionSync/Async throws before one is used
  class NativeSession extends SharedObject {}

  const ensureDatabasePathExists = databasePath => {
    if (databasePath !== ':memory:') ensureParent(pathOf(databasePath));
  };
  const deleteDatabase = databasePath => {
    if (connections.some(c => c.path === databasePath))
      throw new Error(`Unable to delete database '${databasePath}' that is currently open. Close it prior to deletion.`);
    if (databasePath === ':memory:') return;
    const path = pathOf(databasePath);
    if (!fs().info(path).exists) throw new Error(`Database '${databasePath}' not found`);
    for (const suffix of ['', '-wal', '-shm', '-journal']) fs().remove(path + suffix);
  };
  const backup = (destDatabase, destDatabaseName, sourceDatabase, sourceDatabaseName) => {
    const dest = live(destDatabase);
    call('backup', dest.id, destDatabaseName ?? 'main', live(sourceDatabase).id, sourceDatabaseName ?? 'main');
    collect(dest);
  };
  const backupAsync = async (destDatabase, destDatabaseName, sourceDatabase, sourceDatabaseName) => {
    const dest = live(destDatabase);
    await callAsync('backup', dest.id, destDatabaseName ?? 'main', live(sourceDatabase).id, sourceDatabaseName ?? 'main');
    collect(dest);
  };

  const document = directories.document ? toPath(directories.document) : null;
  return Object.assign(module, {
    NativeDatabase,
    NativeStatement,
    NativeSession,
    // the app's files: <data>/files/SQLite, as on Android
    defaultDatabaseDirectory: document ? `${document}/SQLite` : null,
    bundledExtensions: {},
    async ensureDatabasePathExistsAsync(databasePath) { ensureDatabasePathExists(databasePath); },
    ensureDatabasePathExistsSync: ensureDatabasePathExists,
    async deleteDatabaseAsync(databasePath) { deleteDatabase(databasePath); },
    deleteDatabaseSync: deleteDatabase,
    backupDatabaseAsync: backupAsync,
    backupDatabaseSync: backup,
    // SQLiteProvider's assetSource: the asset's file copied to the database's path
    async importAssetDatabaseAsync(databasePath, assetDatabasePath, forceOverwrite) {
      const path = pathOf(databasePath);
      ensureParent(path);
      if (fs().info(path).exists && !forceOverwrite) return;
      const from = toPath(assetDatabasePath);
      if (!fs().info(from).exists) throw new Error(`Could not open database ${assetDatabasePath}.`);
      if (fs().info(path).exists) fs().remove(path);
      fs().copy(from, path);
    },
  });
}
