// expo-file-system/legacy's native module ('ExponentFileSystem') on webOS, over the runtime's
// WebOSFileSystem. Not on a TV: Android's Storage Access Framework, content URIs.
import {bufferOf, decodeBase64, directories, encodeBase64, fs, readBytes, startDownload, startUpload, toPath, unavailable} from './common';
import {decodeUtf8} from '../../Libraries/Network/utf8';

export default function create() {
  const {NativeModule} = globalThis.expo;

  class ExponentFileSystem extends NativeModule {
    documentDirectory = directories.document;
    cacheDirectory = directories.cache;
    bundleDirectory = directories.bundle;

    async getInfoAsync(uri, options = {}) {
      const i = fs().info(toPath(uri));
      if (!i.exists) return {exists: false, isDirectory: false, uri};
      return {exists: true, isDirectory: i.isDirectory, uri, size: i.size, modificationTime: i.modificationTime,
        ...(options.md5 ? {md5: null} : {})};
    }
    async readAsStringAsync(uri, options = {}) {
      const path = toPath(uri);
      if (options.encoding === 'base64') return encodeBase64(readBytes(path, options.position ?? 0, options.length));
      if (options.position != null || options.length != null) {
        return decodeUtf8(readBytes(path, options.position ?? 0, options.length));
      }
      return fs().readText(path);
    }
    async writeAsStringAsync(uri, contents, options = {}) {
      const path = toPath(uri);
      if (options.encoding === 'base64') fs().writeBytes(path, bufferOf(decodeBase64(contents)), !!options.append);
      else fs().writeText(path, contents, !!options.append);
    }
    async deleteAsync(uri, options = {}) {
      const path = toPath(uri);
      if (!fs().info(path).exists) {
        if (options.idempotent) return;
        throw new Error(`File '${uri}' could not be deleted because it could not be found`);
      }
      fs().remove(path);
    }
    async moveAsync({from, to}) { fs().move(toPath(from), toPath(to)); }
    async copyAsync({from, to}) {
      const target = toPath(to);
      if (fs().info(target).exists) fs().remove(target);
      fs().copy(toPath(from), target);
    }
    async makeDirectoryAsync(uri, options = {}) {
      const path = toPath(uri);
      const i = fs().info(path);
      if (i.exists) {
        if (i.isDirectory && options.intermediates) return;
        throw new Error(`Directory '${uri}' could not be created or already exists`);
      }
      fs().makeDirectory(path, !!options.intermediates);
    }
    async readDirectoryAsync(uri) { return fs().readDirectory(toPath(uri)); }
    async getFreeDiskStorageAsync() { return fs().diskSpace(toPath(directories.document)).free; }
    async getTotalDiskCapacityAsync() { return fs().diskSpace(toPath(directories.document)).total; }
    async getContentUriAsync() { throw unavailable('ExponentFileSystem', 'getContentUriAsync'); }

    _tasks = new Map(); // uuid -> download or upload
    // what a task came to; null or undefined when it was cancelled or paused, as on Android
    async _run(uuid, task, result) {
      if (uuid) this._tasks.set(uuid, task);
      try {
        const r = await task.done;
        return r ? result(r) : undefined;
      } catch (e) {
        if (uuid && e.code === 'ERR_CANCELLED') return undefined;
        throw e;
      } finally {
        if (uuid) this._tasks.delete(uuid);
      }
    }
    _download(url, uri, options, uuid, resumeData) {
      const task = startDownload(url, toPath(uri), {headers: options?.headers, resumeData,
        onProgress: uuid ? (written, total) => this.emit('expo-file-system.downloadProgress',
          {uuid, data: {totalBytesWritten: written, totalBytesExpectedToWrite: total}}) : undefined});
      return this._run(uuid, task, r => ({uri, status: r.status, headers: r.headers, mimeType: r.mimeType, ...(options?.md5 ? {md5: null} : {})}));
    }
    _upload(url, uri, options, uuid) {
      const task = startUpload(url, toPath(uri), {...options,
        onProgress: uuid ? (sent, total) => this.emit('expo-file-system.uploadProgress',
          {uuid, data: {totalBytesSent: sent, totalBytesExpectedToSend: total}}) : undefined});
      return this._run(uuid, task, r => r);
    }
    async downloadAsync(url, uri, options) { return this._download(url, uri, options); }
    async downloadResumableStartAsync(url, uri, uuid, options, resumeData) { return this._download(url, uri, options, uuid, resumeData); }
    async downloadResumablePauseAsync(uuid) { return (await this._tasks.get(uuid)?.pause?.()) ?? null; }
    async networkTaskCancelAsync(uuid) { this._tasks.get(uuid)?.cancel(); }
    async uploadAsync(url, uri, options) { return this._upload(url, uri, options); }
    async uploadTaskStartAsync(url, uri, uuid, options) { return this._upload(url, uri, options, uuid); }

    async requestDirectoryPermissionsAsync() { return {granted: false}; }
    async readSAFDirectoryAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
    async makeSAFDirectoryAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
    async createSAFFileAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
  }
  return new ExponentFileSystem();
}
