// expo-sqlite's native module ('ExpoSQLite') on webOS: NativeDatabase, NativeStatement and
// NativeSession over the TurboModule WebOSSQLite (modules/expo-sqlite: SQLite 3.53, built with
// expo-sqlite's options, packaged into apps that depend on expo-sqlite). expo-sqlite's own JS
// (openDatabaseSync/Async, SQLiteProvider, useSQLiteContext, the kv-store, Drizzle's driver) runs
// unchanged on top.
//
// Differences from iOS and Android: the async methods run on the JS thread (the TV has one app at
// a time and SQLite is quick, but a long query holds up the UI while it runs), so a second
// connection to the same file (withExclusiveTransactionAsync's, useNewConnection) cannot wait for
// the first one's lock: its write fails with "database is locked" instead.
import {TurboModuleRegistry} from 'react-native';
import {directories, dirname, fs, toPath} from './common';

const N = TurboModuleRegistry.get('WebOSSQLite');

// SQLite's errors as expo-sqlite's: code ERR_INTERNAL_SQLITE_ERROR
function call(fn, ...args) {
  if (!N) {
    const e = new Error('expo-sqlite: the WebOSSQLite native module is not in this app (react-native-webos packages it into apps that depend on expo-sqlite: rebuild the app)');
    e.code = 'ERR_UNAVAILABLE';
    throw e;
  }
  try {
    return N[fn](...args);
  } catch (e) {
    const message = String(e?.message ?? e).replace(/^Exception in HostFunction: /, '').split('\n')[0];
    const error = new Error(message);
    if (/^Error code /.test(message)) error.code = 'ERR_INTERNAL_SQLITE_ERROR';
    throw error;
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
    if (!watched.has(connection.id)) return;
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
      const open = connections.find(c => c.path === databasePath && !c.options.useNewConnection && sameOptions(c.options, options));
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

  function closeConnection(connection) {
    if (connection.closed) throw new Error('Access to closed resource');
    if (--connection.refs > 0) return;
    try {
      call('close', connection.id, connection.options.finalizeUnusedStatementsBeforeClosing ?? true);
    } catch (e) {
      connection.refs++; // still open: the caller may finalize its statements and close again
      throw e;
    }
    connection.closed = true;
    watched.delete(connection.id);
    connections.splice(connections.indexOf(connection), 1);
  }

  const live = database => {
    const c = database?._connection;
    if (!c || c.closed) throw new Error('Access to closed resource');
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
      if (this._closed) throw new Error('Access to closed resource');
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
    createSessionSync(nativeSession, dbName) {
      const c = live(this);
      nativeSession._id = call('sessionCreate', c.id, dbName ?? 'main');
      nativeSession._connection = c;
      return nativeSession;
    }
    loadExtensionSync(libPath, entryPoint) { call('loadExtension', live(this).id, toPath(libPath), entryPoint ?? null); }

    async initAsync() { return this.initSync(); }
    async isInTransactionAsync() { return this.isInTransactionSync(); }
    async closeAsync() { return this.closeSync(); }
    async execAsync(source) { return this.execSync(source); }
    async serializeAsync(databaseName) { return this.serializeSync(databaseName); }
    async prepareAsync(nativeStatement, source) { return this.prepareSync(nativeStatement, source); }
    async createSessionAsync(nativeSession, dbName) { return this.createSessionSync(nativeSession, dbName); }
    async loadExtensionAsync(libPath, entryPoint) { return this.loadExtensionSync(libPath, entryPoint); }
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

    async runAsync(...args) { return this.runSync(...args); }
    async stepAsync(database) { return this.stepSync(database); }
    async getAllAsync(database) { return this.getAllSync(database); }
    async resetAsync(database) { return this.resetSync(database); }
    async getColumnNamesAsync() { return this.getColumnNamesSync(); }
    async finalizeAsync(database) { return this.finalizeSync(database); }
  }

  class NativeSession extends SharedObject {
    _check(database) {
      if (this._id == null) throw new Error('Access to closed resource');
      return live(database);
    }
    attachSync(database, table) { this._check(database); call('sessionAttach', this._id, table ?? null); }
    enableSync(database, enabled) { this._check(database); call('sessionEnable', this._id, !!enabled); }
    closeSync(database) {
      this._check(database);
      call('sessionClose', this._id);
      this._id = null;
    }
    createChangesetSync(database) { this._check(database); return call('sessionChangeset', this._id, false); }
    createInvertedChangesetSync(database) { this._check(database); return call('sessionChangeset', this._id, true); }
    applyChangesetSync(database, changeset) {
      const c = this._check(database);
      try {
        call('applyChangeset', c.id, changeset);
      } finally {
        collect(c);
      }
    }
    invertChangesetSync(database, changeset) { this._check(database); return call('invertChangeset', changeset); }

    async attachAsync(database, table) { return this.attachSync(database, table); }
    async enableAsync(database, enabled) { return this.enableSync(database, enabled); }
    async closeAsync(database) { return this.closeSync(database); }
    async createChangesetAsync(database) { return this.createChangesetSync(database); }
    async createInvertedChangesetAsync(database) { return this.createInvertedChangesetSync(database); }
    async applyChangesetAsync(database, changeset) { return this.applyChangesetSync(database, changeset); }
    async invertChangesetAsync(database, changeset) { return this.invertChangesetSync(database, changeset); }
  }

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
    async backupDatabaseAsync(...args) { backup(...args); },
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
