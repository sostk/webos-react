// expo-file-system/legacy's native module ('ExponentFileSystem') on webOS, over the runtime's
// WebOSFileSystem. Not on a TV: Android's Storage Access Framework, content URIs, pausing a
// download (resumable downloads restart).
import {bufferOf, decodeBase64, directories, download, encodeBase64, fs, readBytes, toPath, unavailable} from './common';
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

    async downloadAsync(url, uri, options = {}) {
      const r = await download(url, toPath(uri), {headers: options.headers, method: options.httpMethod});
      return {uri, status: r.status, headers: r.headers, mimeType: r.mimeType, ...(options.md5 ? {md5: null} : {})};
    }
    async downloadResumableStartAsync(url, uri, uuid, options = {}) {
      const r = await this.downloadAsync(url, uri, options);
      this.emit('expo-file-system.downloadProgress', {uuid, data: {totalBytesWritten: 0, totalBytesExpectedToWrite: 0}});
      return r;
    }
    async downloadResumablePauseAsync() { throw unavailable('ExponentFileSystem', 'downloadResumablePauseAsync'); }
    async networkTaskCancelAsync() {}

    async uploadAsync(url, uri, options = {}) {
      if (options.uploadType === 1) throw unavailable('ExponentFileSystem', 'multipart upload');
      const res = await fetch(url, {method: options.httpMethod ?? 'POST', headers: options.headers, body: bufferOf(readBytes(toPath(uri)))});
      const headers = {};
      res.headers?.forEach?.((v, k) => { headers[k] = v; });
      return {body: await res.text(), status: res.status, headers, mimeType: headers['content-type']?.split(';')[0] ?? null};
    }
    async uploadTaskStartAsync(url, uri, uuid, options) { return this.uploadAsync(url, uri, options); }

    async requestDirectoryPermissionsAsync() { return {granted: false}; }
    async readSAFDirectoryAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
    async makeSAFDirectoryAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
    async createSAFFileAsync() { throw unavailable('ExponentFileSystem', 'StorageAccessFramework'); }
  }
  return new ExponentFileSystem();
}
