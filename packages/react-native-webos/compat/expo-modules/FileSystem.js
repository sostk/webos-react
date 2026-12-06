// expo-file-system's native module ('FileSystem': File, Directory, Paths) on webOS, over the
// runtime's WebOSFileSystem. Expo's own JS (File, Directory, Paths, the tasks) runs on top.
// Not on a TV: picking files or folders, previews, watching, digests; downloads can't pause.
import {basename, bufferOf, decodeBase64, directories, dirname, download, downloadName, encodeBase64, fs, mimeType,
  readBytes, toPath, toUri, unavailable} from './common';

export default function create() {
  const {NativeModule, SharedObject} = globalThis.expo;
  const pathOf = target => toPath(target?.uri ?? target);
  const isDirectoryTarget = target => target instanceof FileSystemDirectory || (typeof target === 'string' && target.endsWith('/'));

  // where a copy or move of `path` to `destination` (a File, or a Directory to go into) lands
  function destinationPath(path, destination, overwrite) {
    let to = pathOf(destination);
    if (isDirectoryTarget(destination)) to = `${to === '/' ? '' : to}/${basename(path)}`;
    const info = fs().info(to);
    if (info.exists) {
      if (!overwrite) throw new Error(`Destination '${to}' already exists`);
      fs().remove(to);
    }
    return to;
  }

  class Entry extends SharedObject {
    constructor(uri) {
      super();
      this._path = toPath(String(uri));
    }
    get uri() { return toUri(this._path, this instanceof FileSystemDirectory); }
    validatePath() { toPath(this.uri); }
    _info() { return fs().info(this._path); }
    copySync(destination, options = {}) { fs().copy(this._path, destinationPath(this._path, destination, options.overwrite)); }
    async copy(destination, options) { this.copySync(destination, options); }
    moveSync(destination, options = {}) {
      const to = destinationPath(this._path, destination, options.overwrite);
      fs().move(this._path, to);
      this._path = to;
    }
    async move(destination, options) { this.moveSync(destination, options); }
    rename(newName) {
      if (!newName || newName.includes('/')) throw new Error(`Not a name: ${newName}`);
      const to = `${dirname(this._path)}/${newName}`;
      if (fs().info(to).exists) throw new Error(`Destination '${to}' already exists`);
      fs().move(this._path, to);
      this._path = to;
    }
    watch() { throw unavailable('FileSystem', 'watch'); }
  }

  class FileSystemFile extends Entry {
    get exists() { const i = this._info(); return i.exists && !i.isDirectory; }
    _existing() {
      const i = this._info();
      if (!i.exists || i.isDirectory) throw new Error(`File '${this.uri}' does not exist`);
      return i;
    }
    textSync() { this._existing(); return fs().readText(this._path); }
    async text() { return this.textSync(); }
    bytesSync() { return readBytes(this._path); }
    async bytes() { return this.bytesSync(); }
    base64Sync() { return encodeBase64(this.bytesSync()); }
    async base64() { return this.base64Sync(); }
    writeSync(content, options = {}) {
      const append = !!options.append;
      if (typeof content === 'string') {
        if (options.encoding === 'base64') fs().writeBytes(this._path, bufferOf(decodeBase64(content)), append);
        else fs().writeText(this._path, content, append);
      } else {
        fs().writeBytes(this._path, bufferOf(content), append);
      }
    }
    async write(content, options) { this.writeSync(content, options); }
    delete() { this._existing(); fs().remove(this._path); }
    create(options = {}) {
      const i = this._info();
      if (i.exists) {
        if (i.isDirectory || !options.overwrite) throw new Error(`File '${this.uri}' already exists`);
      }
      if (options.intermediates) fs().makeDirectory(dirname(this._path), true);
      fs().writeText(this._path, '', false);
    }
    info(options = {}) {
      const i = this._info();
      if (!i.exists || i.isDirectory) return {exists: false, uri: this.uri};
      return {exists: true, uri: this.uri, size: i.size, modificationTime: Math.round(i.modificationTime * 1000),
        ...(options.md5 ? {md5: null} : {})};
    }
    get size() { const i = this._info(); return i.exists ? i.size : 0; }
    get md5() { return null; }
    get modificationTime() { const i = this._info(); return i.exists ? Math.round(i.modificationTime * 1000) : null; }
    get lastModified() { return this.modificationTime; }
    get creationTime() { return null; }
    get type() { return mimeType(this._path); }
    get contentUri() { return this.uri; }
    async digest() { throw unavailable('FileSystem', 'File.digest'); }
    async canPreview() { return false; }
    async preview() { throw unavailable('FileSystem', 'File.preview'); }
    open() {
      this._existing();
      const path = this._path;
      let offset = 0, open = true;
      const check = () => { if (!open) throw new Error('The file handle is closed'); };
      return {
        get offset() { return open ? offset : null; },
        set offset(v) { check(); offset = Math.max(0, Number(v) || 0); },
        get size() { return open ? fs().info(path).size : null; },
        readBytesSync(length) { check(); const b = readBytes(path, offset, length); offset += b.length; return b; },
        async readBytes(length) { return this.readBytesSync(length); },
        writeBytesSync(bytes) { check(); const buf = bufferOf(bytes); fs().writeBytes(path, buf, false, offset); offset += buf.byteLength; },
        async writeBytes(bytes) { this.writeBytesSync(bytes); },
        close() { open = false; },
      };
    }
  }
  FileSystemFile.pickFileAsync = async () => { throw unavailable('FileSystem', 'File.pickFileAsync'); };

  class FileSystemDirectory extends Entry {
    get exists() { const i = this._info(); return i.exists && i.isDirectory; }
    create(options = {}) {
      const i = this._info();
      if (i.exists) {
        if (options.overwrite) fs().remove(this._path);
        else if (options.idempotent && i.isDirectory) return;
        else throw new Error(`Directory '${this.uri}' already exists`);
      }
      fs().makeDirectory(this._path, !!options.intermediates);
    }
    delete() {
      if (!this.exists) throw new Error(`Directory '${this.uri}' does not exist`);
      fs().remove(this._path);
    }
    createFile(name) {
      const file = new FileSystemFile(toUri(`${this._path}/${name}`));
      file.create();
      return file;
    }
    createDirectory(name) {
      const dir = new FileSystemDirectory(toUri(`${this._path}/${name}`, true));
      dir.create();
      return dir;
    }
    listAsRecords() {
      return fs().readDirectory(this._path).map(name => {
        const p = `${this._path === '/' ? '' : this._path}/${name}`;
        const isDirectory = !!fs().info(p).isDirectory;
        return {isDirectory, uri: toUri(p, isDirectory)};
      });
    }
    _total(path) {
      let total = 0;
      for (const name of fs().readDirectory(path)) {
        const p = `${path}/${name}`;
        const i = fs().info(p);
        total += i.isDirectory ? this._total(p) : i.size;
      }
      return total;
    }
    get size() { return this.exists ? this._total(this._path) : null; }
    info() {
      const i = this._info();
      if (!i.exists || !i.isDirectory) return {exists: false, uri: this.uri};
      return {exists: true, uri: this.uri, size: this._total(this._path), modificationTime: Math.round(i.modificationTime * 1000),
        files: fs().readDirectory(this._path)};
    }
  }
  FileSystemDirectory.pickDirectoryAsync = async () => { throw unavailable('FileSystem', 'Directory.pickDirectoryAsync'); };

  // a download's destination: a File as it is, a Directory gets the name the server gives
  function downloadTarget(url, to, idempotent) {
    return headers => {
      const path = isDirectoryTarget(to) ? `${pathOf(to)}/${downloadName(url, headers)}` : pathOf(to);
      if (fs().info(path).exists && !idempotent) throw new Error(`Destination '${path}' already exists`);
      return path;
    };
  }

  class FileSystemDownloadTask extends SharedObject {
    async start(url, to, options = {}) {
      this._cancelled = false;
      const r = await download(url, downloadTarget(url, to, options.idempotent ?? true), {headers: options.headers});
      if (this._cancelled) { fs().remove(r.path); return null; }
      if (r.status < 200 || r.status >= 300) { fs().remove(r.path); throw new Error(`Download failed with status ${r.status}`); }
      this.emit('progress', {bytesWritten: r.size, totalBytes: r.size});
      return toUri(r.path);
    }
    pause() { throw unavailable('FileSystem', 'DownloadTask.pause'); }
    async resume() { throw unavailable('FileSystem', 'DownloadTask.resume'); }
    async acknowledgeBackgroundCompletionAsync() {}
    cancel() { this._cancelled = true; }
  }

  class FileSystemUploadTask extends SharedObject {
    async start(url, file, options = {}) {
      if (options.uploadType === 1 || options.uploadType === 'multipart') throw unavailable('FileSystem', 'multipart upload');
      const body = readBytes(pathOf(file));
      const res = await fetch(url, {method: options.httpMethod ?? 'POST', headers: options.headers, body: bufferOf(body)});
      const headers = {};
      res.headers?.forEach?.((v, k) => { headers[k] = v; });
      this.emit('progress', {bytesSent: body.length, totalBytes: body.length});
      return {body: await res.text(), status: res.status, headers};
    }
    cancel() {}
  }

  class FileSystemWatcher extends SharedObject {
    start() { throw unavailable('FileSystem', 'watch'); }
    stop() {}
  }

  class FileSystemModule extends NativeModule {
    FileSystemFile = FileSystemFile;
    FileSystemDirectory = FileSystemDirectory;
    FileSystemDownloadTask = FileSystemDownloadTask;
    FileSystemUploadTask = FileSystemUploadTask;
    FileSystemWatcher = FileSystemWatcher;
    documentDirectory = directories.document;
    cacheDirectory = directories.cache;
    bundleDirectory = directories.bundle;
    appleSharedContainers = {};
    get totalDiskSpace() { return fs().diskSpace(toPath(directories.document)).total; }
    get availableDiskSpace() { return fs().diskSpace(toPath(directories.document)).free; }
    info(uri) {
      const i = fs().info(toPath(uri));
      return {exists: i.exists, isDirectory: i.exists ? i.isDirectory : null};
    }
    async downloadFileAsync(url, to, options = {}, uuid) {
      const r = await download(url, downloadTarget(url, to, options.idempotent), {headers: options.headers});
      if (r.status < 200 || r.status >= 300) {
        fs().remove(r.path);
        throw new Error(`Download failed with status ${r.status}`);
      }
      if (uuid) this.emit('downloadProgress', {uuid, data: {bytesWritten: r.size, totalBytes: r.size}});
      return toUri(r.path);
    }
    cancelDownloadAsync() {}
    async pickFileAsync() { throw unavailable('FileSystem', 'pickFileAsync'); }
    async pickDirectoryAsync() { throw unavailable('FileSystem', 'pickDirectoryAsync'); }
    async canPreview() { return false; }
    async preview() { throw unavailable('FileSystem', 'preview'); }
  }
  return new FileSystemModule();
}
