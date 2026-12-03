#include "ModuleLoader.h"

#include <react-native-webos/NativeModule.h>

#include <dirent.h>
#include <dlfcn.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>

namespace rnwebos {
namespace {

std::mutex g_mutex;
bool g_loaded = false;
std::map<std::string, NativeModuleFactory> g_factories;

} // namespace

void loadNativeModuleLibraries(const std::string& appDir) {
  std::lock_guard lock(g_mutex);
  if (g_loaded) return;
  g_loaded = true;
  const std::string dir = appDir + "/lib/modules";
  DIR* d = opendir(dir.c_str());
  if (!d) return;
  std::vector<std::string> files;
  while (dirent* e = readdir(d)) {
    std::string n = e->d_name;
    if (n.size() > 3 && n.compare(n.size() - 3, 3, ".so") == 0) files.push_back(n);
  }
  closedir(d);
  std::sort(files.begin(), files.end());
  for (const auto& f : files) {
    const std::string path = dir + "/" + f;
    // RTLD_LOCAL: each library keeps its own libstdc++ and JSI copies to itself
    void* handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
      std::printf("[modules] %s: %s\n", f.c_str(), dlerror());
      continue;
    }
    using Entry = const NativeModuleLibrary* (*)();
    auto entry = reinterpret_cast<Entry>(dlsym(handle, "rnw_native_modules"));
    const NativeModuleLibrary* lib = entry ? entry() : nullptr;
    if (!lib || !lib->abi || !lib->modules) {
      std::printf("[modules] %s: no rnw_native_modules (not built with the SDK's RNW_NATIVE_MODULES)\n", f.c_str());
      dlclose(handle);
      continue;
    }
    if (std::strcmp(lib->abi, RNW_MODULE_ABI) != 0) {
      std::printf("[modules] %s: built for \"%s\", this runtime is \"%s\": rebuild it with this runtime's SDK\n",
                  f.c_str(), lib->abi, RNW_MODULE_ABI);
      dlclose(handle);
      continue;
    }
    std::string names;
    for (const NativeModuleEntry* m = lib->modules; m->name && m->create; ++m) {
      if (g_factories.count(m->name)) {
        std::printf("[modules] %s: %s already loaded from another library, skipped\n", f.c_str(), m->name);
        continue;
      }
      g_factories[m->name] = m->create;
      names += names.empty() ? m->name : std::string(", ") + m->name;
    }
    std::printf("[modules] %s: %s\n", f.c_str(), names.empty() ? "(no modules)" : names.c_str());
    // the library stays loaded for the process
  }
}

std::shared_ptr<facebook::react::TurboModule> createLoadedNativeModule(
    const std::string& name, const std::shared_ptr<facebook::react::CallInvoker>& jsInvoker) {
  NativeModuleFactory create = nullptr;
  {
    std::lock_guard lock(g_mutex);
    auto it = g_factories.find(name);
    if (it == g_factories.end()) return nullptr;
    create = it->second;
  }
  try {
    return create(jsInvoker);
  } catch (const std::exception& e) {
    std::printf("[modules] %s: create failed: %s\n", name.c_str(), e.what());
  } catch (...) {
    std::printf("[modules] %s: create failed\n", name.c_str());
  }
  return nullptr;
}

} // namespace rnwebos
