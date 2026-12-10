// SPDX-License-Identifier: MIT
//
// The WebOSDirectPlayer native module:
//   available() -> '' or why not
//   needsWindow() -> whether a picture needs a video window (webOS 5+), or else setArea
//   create(json {uri, headers, windowId, dolbyVision, atmos}) -> id, destroy(id)
//   play(id) pause(id) release(id) seek(id, seconds) setSpeed(id, rate) setAudioTrack(id, stream) setSubtitleTrack(id, stream) setSubtitleDelay(id, seconds)
//   setArea(id, 'x,y,w,h')
//   status(id) -> json, tracks(id) -> json
// JS polls status(): nothing here calls JS.
#include <react-native-webos/NativeModule.h>

#include <cstdio>
#include <map>
#include <nlohmann/json.hpp>

#include "Player.h"

using namespace facebook;
using direct::Player;
using facebook::react::TurboModule;
using nlohmann::json;

namespace {

std::string text(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string statusOf(Player& p) {
  const Player::Status s = p.status();
  json pictures = json::array();
  for (const auto& i : s.pictures.pictures) pictures.push_back({{"uri", i.uri}, {"x", i.x}, {"y", i.y}, {"width", i.width}, {"height", i.height}});
  return text({{"state", direct::stateName(s.state)}, {"position", s.position / 1e6}, {"loaded", s.loaded / 1e6}, {"duration", s.duration == direct::kNone ? json(nullptr) : json(s.duration / 1e6)},
               {"buffering", s.buffering}, {"error", s.error}, {"audio", s.audio}, {"text", s.text},
               {"pictures", pictures.empty() ? json(nullptr) : json{{"width", s.pictures.width}, {"height", s.pictures.height}, {"list", pictures}}}});
}

std::string tracksOf(Player& p) {
  json all = json::array();
  for (const direct::Track& t : p.tracks())
    all.push_back({{"index", t.stream}, {"type", t.type}, {"codec", t.codec}, {"language", t.language}, {"title", t.title}, {"default", t.isDefault},
                   {"shown", t.shown}, {"width", t.width}, {"height", t.height}, {"frameRate", t.frameRate}, {"channels", t.channels}});
  return text(all);
}

void areaOf(Player& p, const std::string& s) {
  int x, y, w, h;
  if (std::sscanf(s.c_str(), "%d,%d,%d,%d", &x, &y, &w, &h) == 4 && w > 0 && h > 0) p.setArea(x, y, w, h);
}

// Closing waits for the decoder: not on the JS thread, and one after another.
void retire(std::unique_ptr<Player> p) {
  std::thread([p = std::move(p)]() mutable {
    static std::mutex one;
    std::lock_guard lock(one);
    p.reset();
  }).detach();
}

class DirectPlayer : public TurboModule {
 public:
  explicit DirectPlayer(std::shared_ptr<react::CallInvoker> js) : TurboModule("WebOSDirectPlayer", js) {
    methodMap_["available"] = {0, [](jsi::Runtime& rt, TurboModule&, const jsi::Value*, size_t) -> jsi::Value {
      return jsi::String::createFromUtf8(rt, direct::Decoder::unavailable());
    }};
    methodMap_["needsWindow"] = {0, [](jsi::Runtime&, TurboModule&, const jsi::Value*, size_t) -> jsi::Value { return direct::Decoder::needsWindow(); }};
    methodMap_["create"] = {1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      const json o = n ? json::parse(a[0].asString(rt).utf8(rt), nullptr, false) : json();
      if (!o.is_object()) throw jsi::JSError(rt, "create(options)");
      Player::Options p;
      p.uri = o.value("uri", "");
      p.windowId = o.value("windowId", "");
      p.tv = {o.value("dolbyVision", false) && direct::Decoder::dolbyVision(), o.value("atmos", false), o.value("uhd", false)};
      p.limits = {o.value("maxHeight", 0), o.value("maxBitrate", int64_t(0))};
      p.lossless = o.value("lossless", false);
      if (o.contains("audioDelay") && o["audioDelay"].is_number()) p.audioDelay = o["audioDelay"].get<int64_t>() * 1000;
      const json headers = o.value("headers", json::object());
      for (auto& [name, value] : headers.items())
        if (value.is_string()) p.headers.emplace_back(name, value.get<std::string>());
      auto& self = static_cast<DirectPlayer&>(tm);
      self.players_[++self.last_] = std::make_unique<Player>(std::move(p));
      return self.last_;
    }};
    methodMap_["destroy"] = {1, [](jsi::Runtime&, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      auto& all = static_cast<DirectPlayer&>(tm).players_;
      if (auto it = n ? all.find(int(a[0].asNumber())) : all.end(); it != all.end()) {
        retire(std::move(it->second));
        all.erase(it);
      }
      return jsi::Value::undefined();
    }};
    methodMap_["setArea"] = {2, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      if (Player* p = find(tm, a, n); p && n > 1) areaOf(*p, a[1].asString(rt).utf8(rt));
      return jsi::Value::undefined();
    }};
    action<[](Player& p, double) { p.play(); }>("play");
    action<[](Player& p, double) { p.pause(); }>("pause");
    action<[](Player& p, double) { p.release(); }>("release");
    action<[](Player& p, double s) { p.seek(int64_t(s * 1e6)); }>("seek");
    action<[](Player& p, double s) { p.setAudio(int(s)); }>("setAudioTrack");
    action<[](Player& p, double s) { p.setText(int(s)); }>("setSubtitleTrack");
    action<[](Player& p, double s) { p.setSpeed(s); }>("setSpeed");
    action<[](Player& p, double s) { p.setTextDelay(int64_t(s * 1e6)); }>("setSubtitleDelay");
    reader<statusOf>("status");
    reader<tracksOf>("tracks");
  }
  ~DirectPlayer() override {
    for (auto& [id, p] : players_) retire(std::move(p));
  }

 private:
  static Player* find(TurboModule& tm, const jsi::Value* a, size_t n) {
    auto& all = static_cast<DirectPlayer&>(tm).players_;
    auto it = n ? all.find(int(a[0].asNumber())) : all.end();
    return it == all.end() ? nullptr : it->second.get();
  }
  template <auto Do>
  void action(const char* name) { // (id, number)
    methodMap_[name] = {2, [](jsi::Runtime&, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      if (Player* p = find(tm, a, n)) Do(*p, n > 1 && a[1].isNumber() ? a[1].asNumber() : 0);
      return jsi::Value::undefined();
    }};
  }
  template <auto Get>
  void reader(const char* name) { // (id) -> string
    methodMap_[name] = {1, [](jsi::Runtime& rt, TurboModule& tm, const jsi::Value* a, size_t n) -> jsi::Value {
      Player* p = find(tm, a, n);
      return p ? jsi::Value(jsi::String::createFromUtf8(rt, Get(*p))) : jsi::Value::null();
    }};
  }
  std::map<int, std::unique_ptr<Player>> players_;
  int last_ = 0;
};

} // namespace

RNW_NATIVE_MODULES({"WebOSDirectPlayer", [](std::shared_ptr<react::CallInvoker> js) -> std::shared_ptr<TurboModule> { return std::make_shared<DirectPlayer>(js); }})
