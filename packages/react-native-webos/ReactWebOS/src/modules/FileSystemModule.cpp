#include "FileSystemModule.h"

#include <jsi/jsi.h>

#include <cerrno>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <string>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <vector>

namespace rnwebos {

using namespace facebook;
using react::CallInvoker;
using react::TurboModule;

namespace {

[[noreturn]] void fail(jsi::Runtime& rt, const std::string& what, const std::string& path, int err = errno) {
  throw jsi::JSError(rt, what + " '" + path + "': " + std::strerror(err));
}

std::string pathArg(jsi::Runtime& rt, const jsi::Value* args, size_t n, size_t i, const char* method) {
  if (i >= n || !args[i].isString()) throw jsi::JSError(rt, std::string(method) + ": a path is expected");
  std::string p = args[i].getString(rt).utf8(rt);
  if (p.empty() || p[0] != '/') throw jsi::JSError(rt, std::string(method) + ": not an absolute path '" + p + "'");
  while (p.size() > 1 && p.back() == '/') p.pop_back();
  return p;
}

bool isDir(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

// mkdir -p; false with errno set when it can't
bool makeDirs(const std::string& p) {
  if (p.empty() || isDir(p)) return true;
  auto slash = p.rfind('/');
  if (slash != std::string::npos && slash > 0 && !makeDirs(p.substr(0, slash))) return false;
  return mkdir(p.c_str(), 0700) == 0 || errno == EEXIST;
}

bool removeTree(const std::string& p) {
  struct stat st;
  if (lstat(p.c_str(), &st) != 0) return errno == ENOENT;
  if (S_ISDIR(st.st_mode)) {
    if (DIR* d = opendir(p.c_str())) {
      while (dirent* e = readdir(d)) {
        if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")) continue;
        if (!removeTree(p + "/" + e->d_name)) { int err = errno; closedir(d); errno = err; return false; }
      }
      closedir(d);
    }
    return rmdir(p.c_str()) == 0;
  }
  return unlink(p.c_str()) == 0;
}

bool writeAll(int fd, const char* data, size_t size) {
  while (size > 0) {
    ssize_t w = write(fd, data, size);
    if (w < 0) {
      if (errno == EINTR) continue;
      return false;
    }
    data += w;
    size -= size_t(w);
  }
  return true;
}

bool copyFile(const std::string& from, const std::string& to) {
  int in = open(from.c_str(), O_RDONLY | O_CLOEXEC);
  if (in < 0) return false;
  int out = open(to.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
  if (out < 0) { int err = errno; close(in); errno = err; return false; }
  char buf[64 * 1024];
  bool ok = true;
  for (;;) {
    ssize_t r = read(in, buf, sizeof buf);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) { ok = r == 0; break; }
    if (!writeAll(out, buf, size_t(r))) { ok = false; break; }
  }
  int err = errno;
  close(in);
  if (close(out) != 0) ok = false;
  errno = err;
  return ok;
}

bool copyTree(const std::string& from, const std::string& to) {
  if (!isDir(from)) return copyFile(from, to);
  if (mkdir(to.c_str(), 0700) != 0 && errno != EEXIST) return false;
  DIR* d = opendir(from.c_str());
  if (!d) return false;
  bool ok = true;
  while (dirent* e = readdir(d)) {
    if (!std::strcmp(e->d_name, ".") || !std::strcmp(e->d_name, "..")) continue;
    if (!copyTree(from + "/" + e->d_name, to + "/" + e->d_name)) { ok = false; break; }
  }
  int err = errno;
  closedir(d);
  errno = err;
  return ok;
}

// at >= 0: written there, the rest of the file kept (a FileHandle); else appended or replacing it
void writeData(jsi::Runtime& rt, const std::string& path, const char* data, size_t size, bool append, double at = -1) {
  const int mode = at >= 0 ? 0 : append ? O_APPEND : O_TRUNC;
  int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_CLOEXEC | mode, 0600);
  if (fd < 0) fail(rt, "can't open", path);
  if (at >= 0 && lseek(fd, off_t(at), SEEK_SET) < 0) { int err = errno; close(fd); fail(rt, "can't seek", path, err); }
  bool ok = writeAll(fd, data, size);
  int err = errno;
  if (close(fd) != 0 && ok) { ok = false; err = errno; }
  if (!ok) fail(rt, "can't write", path, err);
}

std::string dataDirectory() {
  const char* d = std::getenv("RNW_DATA_DIR");
  return d && *d ? d : "/tmp/" + std::to_string(getuid()) + "-data";
}

} // namespace

FileSystemModule::FileSystemModule(std::shared_ptr<CallInvoker> jsInvoker, std::string appDir, EmitTransfer emit)
    : TurboModule(kModuleName, std::move(jsInvoker)), appDir_(std::move(appDir)), emit_(std::move(emit)) {
  methodMap_["transfer"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* args, size_t n) -> jsi::Value {
    if (n < 2 || !args[0].isNumber() || !args[1].isObject()) throw jsi::JSError(rt, "transfer(id, options)");
    jsi::Object o = args[1].getObject(rt);
    auto str = [&](const char* name) {
      jsi::Value v = o.getProperty(rt, name);
      return v.isString() ? v.getString(rt).utf8(rt) : std::string();
    };
    auto flag = [&](const char* name) {
      jsi::Value v = o.getProperty(rt, name);
      return v.isBool() && v.getBool();
    };
    auto list = [&](const char* name) {
      std::vector<std::string> out;
      jsi::Value v = o.getProperty(rt, name);
      if (!v.isObject() || !v.getObject(rt).isArray(rt)) return out;
      jsi::Array a = v.getObject(rt).getArray(rt);
      for (size_t i = 0, size = a.size(rt); i < size; ++i) out.push_back(a.getValueAtIndex(rt, i).toString(rt).utf8(rt));
      return out;
    };
    FileTransfer::Request r;
    r.id = int(args[0].getNumber());
    r.upload = flag("upload");
    r.url = str("url");
    r.method = str("method");
    jsi::Value path = o.getProperty(rt, "path");
    r.path = pathArg(rt, &path, 1, 0, "transfer");
    r.headers = list("headers");
    r.resume = flag("resume");
    r.validator = str("validator");
    r.multipart = flag("multipart");
    r.fieldName = str("fieldName");
    r.mimeType = str("mimeType");
    auto fields = list("fields");
    for (size_t i = 0; i + 1 < fields.size(); i += 2) r.fields.emplace_back(fields[i], fields[i + 1]);
    FileTransfer::start(std::move(r), static_cast<FileSystemModule&>(tm).emit_);
    return jsi::Value::undefined();
  }};

  methodMap_["cancelTransfer"] = MethodMetadata{1, [](jsi::Runtime&, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    if (n > 0 && args[0].isNumber()) FileTransfer::cancel(int(args[0].getNumber()));
    return jsi::Value::undefined();
  }};

  methodMap_["getConstants"] = MethodMetadata{0, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value*, size_t) -> jsi::Value {
    auto& self = static_cast<FileSystemModule&>(tm);
    const std::string data = dataDirectory();
    makeDirs(data + "/files");
    makeDirs(data + "/cache");
    jsi::Object c(rt);
    c.setProperty(rt, "documentDirectory", jsi::String::createFromUtf8(rt, data + "/files/"));
    c.setProperty(rt, "cacheDirectory", jsi::String::createFromUtf8(rt, data + "/cache/"));
    c.setProperty(rt, "bundleDirectory", jsi::String::createFromUtf8(rt, self.appDir_ + "/"));
    return c;
  }};

  methodMap_["info"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "info");
    jsi::Object o(rt);
    struct stat st;
    if (stat(p.c_str(), &st) != 0) {
      o.setProperty(rt, "exists", false);
      return o;
    }
    o.setProperty(rt, "exists", true);
    o.setProperty(rt, "isDirectory", S_ISDIR(st.st_mode));
    o.setProperty(rt, "size", double(st.st_size));
    o.setProperty(rt, "modificationTime", double(st.st_mtim.tv_sec) + double(st.st_mtim.tv_nsec) / 1e9);
    return o;
  }};

  methodMap_["readText"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "readText");
    int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail(rt, "can't open", p);
    std::string text;
    char buf[64 * 1024];
    for (;;) {
      ssize_t r = read(fd, buf, sizeof buf);
      if (r < 0 && errno == EINTR) continue;
      if (r < 0) { int err = errno; close(fd); fail(rt, "can't read", p, err); }
      if (r == 0) break;
      text.append(buf, size_t(r));
    }
    close(fd);
    return jsi::String::createFromUtf8(rt, text);
  }};

  // readInto(path, arrayBuffer, fileOffset): fills the buffer from the file at that offset
  methodMap_["readInto"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "readInto");
    if (n < 3 || !args[1].isObject() || !args[1].getObject(rt).isArrayBuffer(rt))
      throw jsi::JSError(rt, "readInto(path, arrayBuffer, offset)");
    auto buffer = args[1].getObject(rt).getArrayBuffer(rt);
    off_t offset = off_t(args[2].isNumber() ? args[2].asNumber() : 0);
    int fd = open(p.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) fail(rt, "can't open", p);
    uint8_t* data = buffer.data(rt);
    size_t size = buffer.size(rt), got = 0;
    while (got < size) {
      ssize_t r = pread(fd, data + got, size - got, offset + off_t(got));
      if (r < 0 && errno == EINTR) continue;
      if (r < 0) { int err = errno; close(fd); fail(rt, "can't read", p, err); }
      if (r == 0) break;
      got += size_t(r);
    }
    close(fd);
    return jsi::Value(double(got));
  }};

  methodMap_["writeText"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "writeText");
    if (n < 2 || !args[1].isString()) throw jsi::JSError(rt, "writeText(path, text, append)");
    const std::string text = args[1].getString(rt).utf8(rt);
    writeData(rt, p, text.data(), text.size(), n > 2 && args[2].isBool() && args[2].getBool());
    return jsi::Value::undefined();
  }};

  methodMap_["writeBytes"] = MethodMetadata{4, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "writeBytes");
    if (n < 2 || !args[1].isObject() || !args[1].getObject(rt).isArrayBuffer(rt))
      throw jsi::JSError(rt, "writeBytes(path, arrayBuffer, append, position)");
    auto buffer = args[1].getObject(rt).getArrayBuffer(rt);
    writeData(rt, p, reinterpret_cast<const char*>(buffer.data(rt)), buffer.size(rt), n > 2 && args[2].isBool() && args[2].getBool(),
        n > 3 && args[3].isNumber() ? args[3].asNumber() : -1);
    return jsi::Value::undefined();
  }};

  methodMap_["remove"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "remove");
    if (p == "/") throw jsi::JSError(rt, "remove: refusing '/'");
    if (!removeTree(p)) fail(rt, "can't delete", p);
    return jsi::Value::undefined();
  }};

  methodMap_["makeDirectory"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "makeDirectory");
    const bool intermediates = n > 1 && args[1].isBool() && args[1].getBool();
    if (intermediates ? !makeDirs(p) : mkdir(p.c_str(), 0700) != 0) fail(rt, "can't create directory", p);
    return jsi::Value::undefined();
  }};

  methodMap_["readDirectory"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "readDirectory");
    DIR* d = opendir(p.c_str());
    if (!d) fail(rt, "can't list", p);
    std::vector<std::string> names;
    while (dirent* e = readdir(d))
      if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, "..")) names.emplace_back(e->d_name);
    closedir(d);
    jsi::Array a(rt, names.size());
    for (size_t i = 0; i < names.size(); i++) a.setValueAtIndex(rt, i, jsi::String::createFromUtf8(rt, names[i]));
    return a;
  }};

  methodMap_["copy"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string from = pathArg(rt, args, n, 0, "copy"), to = pathArg(rt, args, n, 1, "copy");
    if (to == from || to.rfind(from + "/", 0) == 0) throw jsi::JSError(rt, "copy: '" + to + "' is inside '" + from + "'");
    if (!copyTree(from, to)) fail(rt, "can't copy", from);
    return jsi::Value::undefined();
  }};

  methodMap_["move"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string from = pathArg(rt, args, n, 0, "move"), to = pathArg(rt, args, n, 1, "move");
    if (rename(from.c_str(), to.c_str()) == 0) return jsi::Value::undefined();
    if (errno != EXDEV) fail(rt, "can't move", from);
    // another file system (the cache in /tmp, say): copy, then delete
    if (!copyTree(from, to) || !removeTree(from)) fail(rt, "can't move", from);
    return jsi::Value::undefined();
  }};

  methodMap_["diskSpace"] = MethodMetadata{1, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* args, size_t n) -> jsi::Value {
    const std::string p = pathArg(rt, args, n, 0, "diskSpace");
    struct statvfs s;
    if (statvfs(p.c_str(), &s) != 0) fail(rt, "can't stat", p);
    jsi::Object o(rt);
    o.setProperty(rt, "free", double(s.f_bavail) * double(s.f_frsize));
    o.setProperty(rt, "total", double(s.f_blocks) * double(s.f_frsize));
    return o;
  }};
}

} // namespace rnwebos
