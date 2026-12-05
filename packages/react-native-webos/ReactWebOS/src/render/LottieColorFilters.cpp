#include "LottieColorFilters.h"
#include <folly/json.h>
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>

namespace rnwebos {
namespace {

using States = std::set<size_t>; // positions in the keypath still to match (an NFA's states)

struct Matcher {
  std::vector<std::string> keys; // the keypath's names, ending in "**"
  // "**" also matches no name: its state stands for the one after it too
  States closure(States s) const {
    std::vector<size_t> todo(s.begin(), s.end());
    while (!todo.empty()) {
      size_t i = todo.back();
      todo.pop_back();
      if (i < keys.size() && keys[i] == "**" && s.insert(i + 1).second) todo.push_back(i + 1);
    }
    return s;
  }
  States step(const States& s, const std::string& name) const {
    States out;
    for (size_t i : s) {
      if (i >= keys.size()) continue;
      if (keys[i] == "**") out.insert(i);
      else if (keys[i] == "*" || keys[i] == name) out.insert(i + 1);
    }
    return closure(out);
  }
  bool done(const States& s) const { return s.count(keys.size()) != 0; }
};

struct Recolor {
  const LottieColorFilter& f;
  const Matcher& m;
  folly::dynamic& assets;
  std::map<std::pair<std::string, States>, std::string> copies; // (asset id, states) -> its copy's id
  int changed = 0;

  // an opacity property (0..100), static or animated, times the colour's alpha
  void scaleOpacity(folly::dynamic& o) {
    if (f.a >= 1 || !o.isObject()) return;
    auto* k = o.get_ptr("k");
    if (!k) return;
    if (k->isNumber()) *k = k->asDouble() * f.a;
    else if (k->isArray())
      for (auto& kf : *k) {
        if (!kf.isObject()) continue;
        for (const char* p : {"s", "e"})
          if (auto* v = kf.get_ptr(p); v && v->isArray() && !v->empty() && (*v)[0].isNumber()) (*v)[0] = (*v)[0].asDouble() * f.a;
      }
  }
  // gradient stops [offset, r, g, b]... then alpha stops: the colours replaced, alphas kept
  void recolorStops(folly::dynamic& arr, size_t count) {
    if (!arr.isArray()) return;
    for (size_t i = 0; i < count && i * 4 + 3 < arr.size(); ++i) {
      arr[i * 4 + 1] = f.r;
      arr[i * 4 + 2] = f.g;
      arr[i * 4 + 3] = f.b;
    }
  }
  void content(folly::dynamic& item) {
    const auto* ty = item.get_ptr("ty");
    if (!ty || !ty->isString()) return;
    const std::string t = ty->asString();
    if (t == "fl" || t == "st") {
      item["c"] = folly::dynamic::object("a", 0)("k", folly::dynamic::array(f.r, f.g, f.b, 1));
      if (auto* o = item.get_ptr("o")) scaleOpacity(*o);
      ++changed;
    } else if (t == "gf" || t == "gs") {
      auto* g = item.get_ptr("g");
      if (!g || !g->isObject()) return;
      size_t count = g->getDefault("p", 0).isNumber() ? size_t(g->getDefault("p", 0).asInt()) : 0;
      if (auto* k = g->get_ptr("k"); k && k->isObject()) {
        auto* kk = k->get_ptr("k");
        if (kk && kk->isArray() && !kk->empty() && kk->at(0).isNumber()) recolorStops(*kk, count);
        else if (kk && kk->isArray())
          for (auto& kf : *kk)
            if (kf.isObject())
              for (const char* p : {"s", "e"})
                if (auto* v = kf.get_ptr(p)) recolorStops(*v, count);
      }
      if (auto* o = item.get_ptr("o")) scaleOpacity(*o);
      ++changed;
    }
  }
  static std::string nameOf(const folly::dynamic& d) {
    const auto* nm = d.get_ptr("nm");
    return nm && nm->isString() ? nm->asString() : std::string();
  }
  void contents(folly::dynamic& items, const States& s) {
    if (!items.isArray()) return;
    for (auto& item : items) {
      if (!item.isObject()) continue;
      States here = m.step(s, nameOf(item));
      if (here.empty()) continue;
      if (m.done(here)) content(item);
      if (auto* it = item.get_ptr("it")) contents(*it, here); // a group's items
    }
  }
  folly::dynamic* asset(const std::string& id) {
    if (!assets.isArray()) return nullptr;
    for (auto& a : assets)
      if (a.isObject() && a.getDefault("id", "") == id) return &a;
    return nullptr;
  }
  void layers(folly::dynamic& list, const States& s) {
    if (!list.isArray()) return;
    for (auto& layer : list) {
      if (!layer.isObject()) continue;
      States here = m.step(s, nameOf(layer));
      if (here.empty()) continue;
      const int ty = layer.getDefault("ty", -1).isNumber() ? int(layer.getDefault("ty", -1).asInt()) : -1;
      if (ty == 1 && m.done(here)) { // a solid layer: its colour (#rrggbb) and opacity
        char hex[8];
        auto c = [](float v) { return int(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); };
        std::snprintf(hex, sizeof hex, "#%02x%02x%02x", c(f.r), c(f.g), c(f.b));
        layer["sc"] = hex;
        if (auto* ks = layer.get_ptr("ks"); ks && ks->isObject())
          if (auto* o = ks->get_ptr("o")) scaleOpacity(*o);
        ++changed;
      }
      if (auto* shapes = layer.get_ptr("shapes")) contents(*shapes, here);
      if (ty == 0) precomp(layer, here);
    }
  }
  // a precomp layer: its asset's layers, recoloured in a copy of the asset (shared otherwise)
  void precomp(folly::dynamic& layer, const States& s) {
    const auto* ref = layer.get_ptr("refId");
    if (!ref || !ref->isString()) return;
    const std::string id = ref->asString();
    auto key = std::make_pair(id, s);
    if (auto it = copies.find(key); it != copies.end()) {
      layer["refId"] = it->second;
      return;
    }
    folly::dynamic* a = asset(id);
    if (!a || !a->get_ptr("layers")) return;
    folly::dynamic copy = *a;
    int before = changed;
    layers(copy["layers"], s);
    if (changed == before) return; // nothing in it matched: keep sharing it
    std::string copyId = id + "~rnwcf" + std::to_string(copies.size() + 1);
    copy["id"] = copyId;
    assets.push_back(std::move(copy));
    copies[key] = copyId;
    layer["refId"] = copyId;
  }
};

std::vector<std::string> split(const std::string& path) {
  std::vector<std::string> out;
  size_t start = 0;
  while (true) {
    size_t dot = path.find('.', start);
    out.push_back(path.substr(start, dot == std::string::npos ? std::string::npos : dot - start));
    if (dot == std::string::npos) break;
    start = dot + 1;
  }
  while (!out.empty() && out.back().empty()) out.pop_back(); // (Android drops trailing empties)
  return out;
}

} // namespace

std::string applyLottieColorFilters(const std::string& json, const std::vector<LottieColorFilter>& filters) {
  if (filters.empty()) return json;
  folly::dynamic doc;
  try {
    doc = folly::parseJson(json);
  } catch (const std::exception&) {
    return json; // ThorVG reports it
  }
  if (!doc.isObject() || !doc.get_ptr("layers")) return json;
  if (!doc.get_ptr("assets")) doc["assets"] = folly::dynamic::array();
  int changed = 0;
  for (const auto& f : filters) { // in order: a later filter wins where both match
    Matcher m;
    m.keys = split(f.keypath);
    m.keys.push_back("**");
    Recolor r{f, m, doc["assets"]};
    r.layers(doc["layers"], m.closure({0}));
    if (!r.changed) std::printf("[lottie] colorFilters: nothing matches \"%s\"\n", f.keypath.c_str());
    changed += r.changed;
  }
  return changed ? folly::toJson(doc) : json;
}

} // namespace rnwebos
