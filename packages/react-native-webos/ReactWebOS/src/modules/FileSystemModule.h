// WebOSFileSystem: the app's files (expo-file-system on webOS: compat/expo-modules/FileSystem.js).
// Plain synchronous calls on absolute paths; the JS side makes them Expo's async API.
//   getConstants() -> {documentDirectory, cacheDirectory, bundleDirectory}  (each ends with '/')
//   info(path) -> {exists, isDirectory, size, modificationTime (s)}
//   readText(path) -> string (UTF-8)            readInto(path, arrayBuffer, fileOffset) -> bytes read
//   writeText(path, text, append)               writeBytes(path, arrayBuffer, append, position?)
//   remove(path) (recursive; a missing path is no error)   makeDirectory(path, intermediates)
//   readDirectory(path) -> [names]              copy(from, to) (recursive)   move(from, to)
//   diskSpace(path) -> {free, total} (bytes)
//   transfer(id, {upload, url, method, path, headers: ["Name: value"], resume, validator, multipart,
//     fieldName, mimeType, fields: [name, value, ...]}): a download or an upload (platform/FileTransfer.h)
//   cancelTransfer(id)
//   events: DeviceEventEmitter 'webosFileTransfer' {id, done, bytes, total}, and when done also
//     {error, cancelled, status, headers: [name, value, ...], body}
// documentDirectory is <data>/files/ and cacheDirectory <data>/cache/, in the app's data
// directory (RNW_DATA_DIR, platform/ModuleLoader.cpp): they survive restarts and reinstalls.
#pragma once
#include <ReactCommon/TurboModule.h>
#include <functional>
#include <string>
#include "../platform/FileTransfer.h"

namespace rnwebos {

class FileSystemModule : public facebook::react::TurboModule {
 public:
  static constexpr const char* kModuleName = "WebOSFileSystem";
  using EmitTransfer = std::function<void(const FileTransfer::Event&)>;
  FileSystemModule(std::shared_ptr<facebook::react::CallInvoker> jsInvoker, std::string appDir, EmitTransfer emit);

 private:
  std::string appDir_;
  EmitTransfer emit_;
};

} // namespace rnwebos
