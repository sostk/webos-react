#include <atomic>
#include "GLMountingManager.h"
#include "../ComponentRegistry.h"

#include "../components/textinput/WebOSTextInput.h"
#include "../components/video/WebOSVideoSurface.h"
#include "../components/lottie/LottieAnimationView.h"
#include "../components/webview/WebOSWebView.h"
#include "../components/svg/WebOSSvg.h"
#include "../components/view/WebOSView.h"
#include "../modules/MediaPlayerModule.h"
#include "../platform/VideoPlane.h"
#include "../text/TextLayout.h"
#include "AudioGuidance.h"
#include "SvgTextPath.h"
#include <optional>
#include <react/renderer/components/image/ImageEventEmitter.h>
#include <react/renderer/components/image/ImageProps.h>
#include <react/renderer/components/scrollview/ScrollViewEventEmitter.h>
#include <react/renderer/components/text/ParagraphShadowNode.h>
#include <react/renderer/components/view/ViewProps.h>
#include <react/renderer/components/view/conversions.h>
#include <react/renderer/core/PropsParserContext.h>
#include <react/renderer/graphics/conversions.h>
#include <react/utils/ContextContainer.h>
#include <react/renderer/core/ConcreteState.h>
#include <react/renderer/components/modal/ModalHostViewState.h>
#include <react/renderer/components/FBReactNativeSpec/EventEmitters.h>
#include <react/renderer/graphics/Color.h>
#include <algorithm>
#include <cstdio>
#include <limits>
#include <cmath>
#include <cstring>
#include <functional>

using namespace facebook::react;

namespace rnwebos {

// TextInput text is UTF-8; the editor counts code points; JS counts UTF-16 code units.
static int cpCount(const std::string& s) {
  int n = 0;
  for (unsigned char c : s) n += (c & 0xC0) != 0x80;
  return n;
}
static size_t byteOf(const std::string& s, int cp) { // byte offset of code point cp (or the end)
  int n = 0;
  for (size_t i = 0; i < s.size(); ++i)
    if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80 && n++ == cp) return i;
  return s.size();
}
static size_t utf8Len(unsigned char c) { return c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1; }
static int u16Of(const std::string& s, int cp) {
  int u = 0, n = 0;
  for (size_t i = 0; i < s.size() && n < cp; ++n) {
    size_t len = utf8Len(s[i]);
    u += len == 4 ? 2 : 1;
    i += len;
  }
  return u;
}
static int cpOfU16(const std::string& s, int u16) {
  int u = 0, n = 0;
  for (size_t i = 0; i < s.size() && u < u16; ++n) {
    size_t len = utf8Len(s[i]);
    u += len == 4 ? 2 : 1;
    i += len;
  }
  return n;
}


static int imageBoxW(const ShadowView& sv, const Mat4& m, const ImageProps& p, float scale);
static int imageBoxH(const ShadowView& sv, const Mat4& m, const ImageProps& p, float scale);

// Whether a line goes to the right edge: Right, or the paragraph's start/end side by its direction
// (natural, start and justified follow the start side; end the other one).
static bool alignsRight(TextAlignment a, bool rtl) {
  if (a == TextAlignment::Right) return true;
  if (a == TextAlignment::Left || a == TextAlignment::Center) return false;
  return a == TextAlignment::End ? !rtl : rtl;
}

static RGBA toRGBA(const SharedColor& c) {
  if (!c) return {};
  auto cc = colorComponentsFromColor(c);
  return {cc.red, cc.green, cc.blue, cc.alpha};
}

void GLMountingManager::executeMount(SurfaceId surfaceId, MountingTransaction&& transaction) {
  std::lock_guard lock(mutex_);
  pending_.push_back({surfaceId, transaction.getMutations()});
}

void GLMountingManager::dispatchCommand(const ShadowView& view, const std::string& name,
                                        const folly::dynamic& args) {
  // Commands arrive on the JS thread; run them with the other UI work.
  std::lock_guard lock(mutex_);
  pendingCommands_.push_back({view.tag, name, args});
}

void GLMountingManager::synchronouslyUpdateViewOnUIThread(Tag tag, const folly::dynamic& props) {
  std::lock_guard lock(directMutex_);
  auto& cur = directRaw_[tag];
  if (!cur.isObject()) cur = folly::dynamic::object();
  for (const auto& [k, v] : props.items()) cur[k] = v;
}

void GLMountingManager::parseDirectProps() {
  std::unordered_map<Tag, folly::dynamic> raw;
  {
    std::lock_guard lock(directMutex_);
    raw = directRaw_;
  }
  static const ContextContainer context;
  PropsParserContext parser{-1, context};
  direct_.clear();
  for (const auto& [tag, props] : raw) {
    DirectProps d;
    if (auto* o = props.get_ptr("opacity"); o && o->isNumber()) d.opacity = float(o->asDouble());
    if (auto* t = props.get_ptr("transform"); t && t->isArray()) {
      Transform tr;
      fromRawValue(parser, RawValue(*t), tr);
      d.transform = tr;
    }
    if (auto* c = props.get_ptr("backgroundColor"); c && c->isNumber()) {
      SharedColor color;
      fromRawValue(parser, RawValue(*c), color);
      d.backgroundColor = color;
    }
    direct_[tag] = d;
  }
}

ComponentRegistryFactory GLMountingManager::getComponentRegistryFactory() {
  return defaultComponentRegistryFactory();
}

bool GLMountingManager::initGL() { return painter_.init(); }

// Before a transaction is applied: each view it removes for good (not moved) whose subtree holds
// a view marked for an exiting animation becomes a ghost (the outermost removed one only).
void GLMountingManager::captureGhosts(SurfaceId surface, const ViewTree& tree, const ShadowViewMutationList& mutations) {
  std::unordered_set<Tag> removed, inserted;
  for (const auto& m : mutations) {
    if (m.type == ShadowViewMutation::Remove) removed.insert(m.oldChildShadowView.tag);
    else if (m.type == ShadowViewMutation::Insert) inserted.insert(m.newChildShadowView.tag);
  }
  for (const auto& m : mutations) {
    if (m.type != ShadowViewMutation::Remove) continue;
    const Tag tag = m.oldChildShadowView.tag;
    if (inserted.count(tag)) continue;
    bool inner = false; // under another view this removes: that one is the ghost
    for (const HostView* h = tree.find(tag); h && h->parent >= 0; h = tree.find(h->parent))
      if (removed.count(h->parent) && !inserted.count(h->parent)) { inner = true; break; }
    if (inner) continue;
    std::unordered_set<Tag> waiting;
    std::vector<Tag> stack{tag};
    while (!stack.empty()) {
      Tag t = stack.back();
      stack.pop_back();
      if (exiting_.count(t)) waiting.insert(t);
      if (const HostView* h = tree.find(t)) stack.insert(stack.end(), h->children.begin(), h->children.end());
    }
    if (waiting.empty()) continue;
    size_t index = 0;
    if (const HostView* p = tree.find(m.parentTag)) {
      auto it = std::find(p->children.begin(), p->children.end(), tag);
      index = size_t(it - p->children.begin());
    }
    for (Tag t : waiting) exiting_.erase(t);
    ghosts_.push_back({tree.copySubtree(tag), surface, tag, m.parentTag, index, std::move(waiting), lastTick_ + 5});
  }
}

void GLMountingManager::dropGhost(size_t i) {
  {
    std::lock_guard lock(directMutex_);
    for (const auto& [t, hv] : ghosts_[i].tree->views()) directRaw_.erase(t);
  }
  for (const auto& [t, hv] : ghosts_[i].tree->views()) {
    direct_.erase(t);
    layouts_.erase(t);
    imageEventsSent_.erase(t);
  }
  ghosts_.erase(ghosts_.begin() + long(i));
}

void GLMountingManager::paintGhosts(Tag parent, size_t index, bool andAfter, const Mat4& model, float opacity, float scale) {
  for (const auto& g : ghosts_) {
    if (g.parent != parent || (andAfter ? g.index < index : g.index != index)) continue;
    if (const HostView* root = g.tree->find(g.root)) paint(*g.tree, *root, model, opacity, scale);
  }
}

bool GLMountingManager::drainPending() {
  std::vector<Pending> batch;
  std::vector<Command> commands;
  {
    std::lock_guard lock(mutex_);
    batch.swap(pending_);
    commands.swap(pendingCommands_);
  }
  for (auto& p : batch) {
    auto& tree = trees_[p.surfaceId];
    if (!tree) tree = std::make_unique<ViewTree>(p.surfaceId); // root view tag == surface id
    if (!exiting_.empty()) captureGhosts(p.surfaceId, *tree, p.mutations);
    tree->apply(p.mutations);
    for (size_t i = ghosts_.size(); i-- > 0;) // a ghost goes with its parent
      if (ghosts_[i].surface == p.surfaceId && !tree->find(ghosts_[i].parent)) dropGhost(i);
    // a deleted view's per-tag state goes with it (a FlatList deletes and creates views all the
    // time: kept, these maps grew for the app's life, and the direct props are parsed every frame)
    std::vector<Tag> deleted;
    for (const auto& m : p.mutations)
      if (m.type == ShadowViewMutation::Delete) deleted.push_back(m.oldChildShadowView.tag);
    if (!deleted.empty()) {
      {
        std::lock_guard lock(directMutex_);
        for (Tag t : deleted) directRaw_.erase(t);
      }
      for (Tag t : deleted) {
        exiting_.erase(t);
        direct_.erase(t);
        imageEventsSent_.erase(t);
        layouts_.erase(t);
      }
    }
    if (onMounted_) onMounted_(p.surfaceId);
  }
  if (!batch.empty()) { // before the commands: they may address a view mounted in this batch (autoFocus)
    syncEditors();
    syncVideos();
    syncLotties();
    syncWebViews();
    syncSvgs();
    syncModals();
    refreshScrollers();
  }
  bool commandsChanged = !commands.empty();
  for (auto& c : commands) {
    if (c.name == "rnwExiting") { // [marked]
      if (c.args.isArray() && c.args.size() && c.args[0].isBool() && !c.args[0].asBool()) exiting_.erase(c.tag);
      else exiting_.insert(c.tag);
      continue;
    }
    if (c.name == "rnwGhost") { // [props]: opacity, transform, backgroundColor of a view in a ghost
      if (c.args.isArray() && c.args.size() && c.args[0].isObject()) synchronouslyUpdateViewOnUIThread(c.tag, c.args[0]);
      for (auto& g : ghosts_)
        if (g.tree->find(c.tag)) g.deadline = lastTick_ + 5;
      continue;
    }
    if (c.name == "rnwGhostDone") {
      for (size_t i = ghosts_.size(); i-- > 0;)
        if (ghosts_[i].waiting.erase(c.tag) && ghosts_[i].waiting.empty()) dropGhost(i);
      exiting_.erase(c.tag);
      continue;
    }
    if (auto ed = editors_.find(c.tag); ed != editors_.end()) {
      if (c.name == "focus") beginEditing(c.tag);
      else if (c.name == "blur") { if (editing_ == c.tag) endEditing(false); }
      else if (c.name == "setTextAndSelection" && c.args.isArray() && c.args.size() >= 2) {
        // [eventCount, text or null, start, end]: ignored if the user has typed since (as Android)
        auto& e = ed->second;
        int count = c.args[0].isNumber() ? int(c.args[0].asDouble()) : 0;
        if (count < e.eventCount) continue;
        bool textChanged = c.args[1].isString() && c.args[1].asString() != e.text;
        if (textChanged) e.text = c.args[1].asString();
        auto num = [&](size_t i) { return c.args.size() > i && c.args[i].isNumber() ? int(c.args[i].asDouble()) : -1; };
        int start = num(2), end = num(3);
        if (start >= 0) {
          if (end < 0) end = start;
          if (editing_ != c.tag) e.selectionFromJS = true;
          setSelection(c.tag, cpOfU16(e.text, start), cpOfU16(e.text, end));
        } else if (textChanged) {
          int n = cpCount(e.text);
          setSelection(c.tag, n, n);
        }
        editorDirty_ = true;
      }
      continue;
    }
    if (c.name == "requestTVFocus") { // react-native-tvos's View ref method
      focus().requestFocus(c.tag);
      continue;
    }
    if (lottie_.has(c.tag)) {
      lottie_.command(c.tag, c.name, c.args);
      continue;
    }
    if (webviews_.has(c.tag)) {
      if (c.name == "requestFocus") focus().requestFocus(c.tag);
      else webviews_.command(c.tag, c.name, c.args);
      continue;
    }
    auto it = scrollers_.find(c.tag);
    if (it == scrollers_.end()) {
      std::printf("[command] tag=%d %s (unsupported)\n", c.tag, c.name.c_str());
      continue;
    }
    auto& sc = it->second;
    auto num = [&](size_t i, double d) { return c.args.isArray() && c.args.size() > i && c.args[i].isNumber() ? c.args[i].asDouble() : d; };
    auto flag = [&](size_t i) { return c.args.isArray() && c.args.size() > i && c.args[i].isBool() ? c.args[i].asBool() : true; };
    if (c.name == "scrollTo") setScrollTarget(sc, {Float(num(0, 0)), Float(num(1, 0))}, flag(2));
    else if (c.name == "scrollToEnd") setScrollTarget(sc, {sc.content.width, sc.content.height}, flag(0));
  }
  bool dialogOpened = dialog_.adoptPending();
  if (dialogOpened && editing_ >= 0) { // the dialog takes the remote and the keyboard
    endEditing(false);                  // (which hides the keyboard: a prompt wants it back)
    if (dialog_.isEditing() && keyboard_) keyboard_(true);
  }
  bool imagesChanged = images_.uploadReady() || dialogOpened;
  images_.trim(imageBudget()); // texture budget: TVs have 1-3 GB shared with the GPU
  if ((imagesChanged || commandsChanged) && batch.empty()) return true;
  // pressable SVG elements' shapes are known once drawn: focus takes them then
  if (!batch.empty() || std::exchange(svgShapesChanged_, false)) updateFocus();
  if (!batch.empty()) mountedSinceSpeech_ = true;
  return !batch.empty();
}

void GLMountingManager::syncModals() {
  std::set<Tag> present;
  for (auto& [sid, tree] : trees_) {
    const HostView* root = tree->find(tree->rootTag());
    Size screen = root ? root->view.layoutMetrics.frame.size : Size{};
    if (screen.width <= 0 || screen.height <= 0) screen = {1920, 1080};
    for (const auto& [tag, hv] : tree->views()) {
      const auto& sv = hv.view;
      if (!sv.componentName || std::strcmp(sv.componentName, "ModalHostView") != 0) continue;
      present.insert(tag);
      if (auto st = std::dynamic_pointer_cast<const ConcreteState<ModalHostViewState>>(sv.state)) {
        const Size s = st->getData().screenSize;
        if (s.width != screen.width || s.height != screen.height) st->updateState(ModalHostViewState{screen});
      }
      if (shownModals_.insert(tag).second && sv.eventEmitter)
        std::static_pointer_cast<const ModalHostViewEventEmitter>(sv.eventEmitter)->onShow({});
    }
  }
  for (auto it = shownModals_.begin(); it != shownModals_.end();) it = present.count(*it) ? std::next(it) : shownModals_.erase(it);
}

bool GLMountingManager::requestCloseModal() {
  if (shownModals_.empty()) return false;
  // the topmost: painted last
  for (auto it = paintedModals_.rbegin(); it != paintedModals_.rend(); ++it) {
    if (!shownModals_.count(it->tag) || !it->eventEmitter) continue;
    std::static_pointer_cast<const ModalHostViewEventEmitter>(it->eventEmitter)->onRequestClose({});
    return true;
  }
  return true; // shown but not painted yet: BACK still belongs to it
}

namespace {
std::atomic<int> g_memoryPressure{0};
}

void GLMountingManager::setMemoryPressure(int level) { g_memoryPressure = std::clamp(level, 0, 3); }

// Image textures kept (least recently drawn dropped first): 1/32 of RAM, 32-96 MB, halved for each
// memory level above normal. Images are drawn only when on screen (culling), so this holds what is
// visible plus recently seen rows.
size_t GLMountingManager::imageBudget() {
  static const size_t budget = [] {
    size_t kb = 0;
    if (FILE* f = std::fopen("/proc/meminfo", "r")) {
      if (std::fscanf(f, "MemTotal: %zu kB", &kb) != 1) kb = 0;
      std::fclose(f);
    }
    size_t b = kb ? kb * (1024 / 32) : size_t(64) << 20; // RAM / 32 (not in bytes first: 4 GB overflows 32 bits)
    b = std::clamp(b, size_t(32) << 20, size_t(96) << 20);
    std::printf("[images] texture budget %zu MB (RAM %zu MB)\n", b >> 20, kb >> 10);
    return b;
  }();
  return budget >> g_memoryPressure.load(std::memory_order_relaxed);
}

static AttributedString fpsString(const std::string& text) {
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.fontSize = 22;
  attrs.fontWeight = FontWeight::Weight600;
  attrs.foregroundColor = colorFromRGBA(120, 255, 140, 255);
  AttributedString str;
  AttributedString::Fragment f;
  f.string = text;
  f.textAttributes = attrs;
  str.appendFragment(std::move(f));
  return str;
}

void GLMountingManager::setFpsText(const std::string& text) {
  if (text == fpsText_) return;
  fpsText_ = text;
  fpsLayout_.reset();
}

void GLMountingManager::paintFps(float scale) {
  if (fpsText_.empty()) return;
  const auto str = fpsString(fpsText_);
  if (!fpsLayout_) fpsLayout_ = layoutParagraph(str, ParagraphAttributes{}, std::numeric_limits<float>::infinity(), scale);
  const float pad = 8, margin = 12;
  float w = fpsLayout_->width + 2 * pad, h = fpsLayout_->height + 2 * pad;
  float x = fbWidth_ / scale - margin - w, y = margin;
  BoxStyle bg;
  bg.width = w * scale;
  bg.height = h * scale;
  bg.fill = {0, 0, 0, 0.7f};
  for (float& r : bg.radii) r = 6 * scale;
  painter_.drawBox(mat4Translate(x * scale, y * scale), bg);
  std::vector<GLPainter::GlyphQuad> q;
  for (const auto& line : fpsLayout_->lines)
    for (const auto& g : line.glyphs)
      q.push_back({g.face, g.glyph, g.pixelSize, (x + pad + g.x + g.dx) * scale, (y + pad + line.baseline - g.dy) * scale,
                   {120 / 255.f, 1, 140 / 255.f, 1}});
  painter_.drawGlyphs(mat4Identity(), q, 1);
}

bool GLMountingManager::render(int fbWidth, int fbHeight, float scale) {
  parseDirectProps();
  fbWidth_ = fbWidth;
  fbHeight_ = fbHeight;
  cullCount_ = 0;
  images_.beginPass();
  if (++frameNo_ % 600 == 0) // drop layouts of Text views not painted for ~600 frames
    for (auto it = layouts_.begin(); it != layouts_.end();)
      it = frameNo_ - it->second.usedFrame > 600 ? layouts_.erase(it) : std::next(it);
  // with video on screen the UI layer must be see-through where nothing is drawn
  filterStack_.clear();
  painter_.beginFrame(fbWidth, fbHeight, videos_.empty() ? RGBA{0, 0, 0, 1} : RGBA{0, 0, 0, 0});
  if (editing_ < 0) panTarget_ = 0; // else paintTextInput sets it for the edited input
  const Mat4 panned = mat4Translate(0, -pan_ * scale);
  paintedModals_.clear();
  for (auto& [sid, tree] : trees_) { // surfaces in id order: the app, then LogBox's
    modalsToPaint_.clear();
    if (const HostView* root = tree->find(tree->rootTag())) {
      paint(*tree, *root, panned, 1.0f, scale);
    }
    // <Modal> content, above the surface, from the screen's origin (a modal inside one is added on)
    for (size_t i = 0; i < modalsToPaint_.size(); ++i) {
      auto [mtree, modal] = modalsToPaint_[i];
      paintedModals_.push_back(modal->view);
      for (Tag child : modal->children)
        if (const HostView* c = mtree->find(child)) paint(*mtree, *c, panned, 1.0f, scale);
    }
  }
  modalsToPaint_.clear();
  painter_.setScissor(0, 0, -1, -1);
  dialog_.paint(painter_, fbWidth, fbHeight, scale); // modal, above every surface
  painter_.setScissor(0, 0, -1, -1);
  paintFps(scale);
  return painter_.endFrame();
}


// --- CSS filter's colour functions (the Filter Effects spec's matrices, as browsers use): each a
// 4x5 matrix on straight colour, rows r, g, b, a of (r, g, b, a, constant). A chain composes into
// one matrix, and a filtered view's matrix composes with its filtered ancestors', so every draw
// in the subtree costs one matrix multiply in its shader. blur() draws the box and subtree
// offscreen and blurs it (GLPainter::pushBlur). opacity() is the view's opacity; drop-shadow()
// is drawn as its box's shadow.
namespace {
using CM = std::array<float, 20>;
CM cmIdentity() { return {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0}; }
CM cmRGB(const float m[9], float off = 0) {
  return {m[0], m[1], m[2], 0, off, m[3], m[4], m[5], 0, off, m[6], m[7], m[8], 0, off, 0, 0, 0, 1, 0};
}
// a after b (b applied first)
CM cmMul(const CM& a, const CM& b) {
  CM r{};
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 5; ++j) {
      float v = j == 4 ? a[i * 5 + 4] : 0;
      for (int k = 0; k < 4; ++k) v += a[i * 5 + k] * b[k * 5 + j];
      r[i * 5 + j] = v;
    }
  }
  return r;
}
bool cmOf(const FilterFunction& f, CM& out) {
  if (!std::holds_alternative<Float>(f.parameters)) return false;
  float a = float(std::get<Float>(f.parameters));
  switch (f.type) {
    case FilterType::Brightness: { float m[9] = {a, 0, 0, 0, a, 0, 0, 0, a}; out = cmRGB(m); return true; }
    case FilterType::Contrast: { float m[9] = {a, 0, 0, 0, a, 0, 0, 0, a}; out = cmRGB(m, 0.5f - 0.5f * a); return true; }
    case FilterType::Invert: {
      a = std::clamp(a, 0.0f, 1.0f);
      float d = 1 - 2 * a, m[9] = {d, 0, 0, 0, d, 0, 0, 0, d};
      out = cmRGB(m, a);
      return true;
    }
    case FilterType::Grayscale: {
      float s = 1 - std::clamp(a, 0.0f, 1.0f);
      float m[9] = {0.2126f + 0.7874f * s, 0.7152f - 0.7152f * s, 0.0722f - 0.0722f * s,
                    0.2126f - 0.2126f * s, 0.7152f + 0.2848f * s, 0.0722f - 0.0722f * s,
                    0.2126f - 0.2126f * s, 0.7152f - 0.7152f * s, 0.0722f + 0.9278f * s};
      out = cmRGB(m);
      return true;
    }
    case FilterType::Sepia: {
      float s = 1 - std::clamp(a, 0.0f, 1.0f);
      float m[9] = {0.393f + 0.607f * s, 0.769f - 0.769f * s, 0.189f - 0.189f * s,
                    0.349f - 0.349f * s, 0.686f + 0.314f * s, 0.168f - 0.168f * s,
                    0.272f - 0.272f * s, 0.534f - 0.534f * s, 0.131f + 0.869f * s};
      out = cmRGB(m);
      return true;
    }
    case FilterType::Saturate: {
      float s = std::max(a, 0.0f);
      float m[9] = {0.213f + 0.787f * s, 0.715f - 0.715f * s, 0.072f - 0.072f * s,
                    0.213f - 0.213f * s, 0.715f + 0.285f * s, 0.072f - 0.072f * s,
                    0.213f - 0.213f * s, 0.715f - 0.715f * s, 0.072f + 0.928f * s};
      out = cmRGB(m);
      return true;
    }
    case FilterType::HueRotate: {
      float r = a * float(M_PI) / 180, c = std::cos(r), s = std::sin(r);
      float m[9] = {0.213f + c * 0.787f - s * 0.213f, 0.715f - c * 0.715f - s * 0.715f, 0.072f - c * 0.072f + s * 0.928f,
                    0.213f - c * 0.213f + s * 0.143f, 0.715f + c * 0.285f + s * 0.140f, 0.072f - c * 0.072f - s * 0.283f,
                    0.213f - c * 0.213f - s * 0.787f, 0.715f - c * 0.715f + s * 0.715f, 0.072f + c * 0.928f + s * 0.072f};
      out = cmRGB(m);
      return true;
    }
    default: return false;
  }
}
} // namespace

// Pushes a view's colour filter (composed with the enclosing ones) for its box and subtree.
struct FilterScope {
  GLMountingManager* gl;
  bool pushed = false, blurred = false;
  int shadows = 0;
  ~FilterScope() {
    if (blurred) gl->painter_.popBlur();
    for (; shadows > 0; --shadows) gl->painter_.popBlur();
    if (!pushed) return;
    gl->filterStack_.pop_back();
    gl->painter_.setColorFilter(gl->filterStack_.empty() ? nullptr : gl->filterStack_.back().data());
  }
  // boxed: the view has a background or border, whose box's shadow paintBox draws as its
  // drop-shadow(); else the drop shadow takes the shape of what it draws (text, images, children)
  void push(const std::vector<FilterFunction>& filters, float& opacity, float scale, bool boxed) {
    CM m = cmIdentity();
    bool any = false;
    // several drop-shadow()s as CSS chains them: each casts the shadow of what the ones before it
    // made (the view and their shadows), so the last is the outermost layer, pushed first
    if (!boxed)
      for (auto it = filters.rbegin(); it != filters.rend(); ++it)
        if (it->type == FilterType::DropShadow && std::holds_alternative<DropShadowParams>(it->parameters)) {
          const auto& d = std::get<DropShadowParams>(it->parameters);
          gl->painter_.pushDropShadow(float(d.standardDeviation) * scale, d.color ? toRGBA(d.color) : RGBA{0, 0, 0, 1},
                                      float(d.offsetX) * scale, float(d.offsetY) * scale);
          ++shadows;
        }
    for (const auto& f : filters) {
      if (f.type == FilterType::Opacity && std::holds_alternative<Float>(f.parameters)) {
        opacity *= std::clamp(float(std::get<Float>(f.parameters)), 0.0f, 1.0f);
        continue;
      }
      if (f.type == FilterType::Blur && std::holds_alternative<Float>(f.parameters)) {
        if (!blurred) { // (one blur a view: a second in the chain adds to it as Gaussians do)
          float sigma = 0;
          for (const auto& b : filters)
            if (b.type == FilterType::Blur && std::holds_alternative<Float>(b.parameters)) {
              float s = float(std::get<Float>(b.parameters)) * scale;
              sigma = std::sqrt(sigma * sigma + s * s);
            }
          gl->painter_.pushBlur(sigma);
          blurred = true;
        }
        continue;
      }
      CM one;
      if (cmOf(f, one)) { m = cmMul(one, m); any = true; }
    }
    if (!any) return;
    if (!gl->filterStack_.empty()) m = cmMul(gl->filterStack_.back(), m);
    gl->filterStack_.push_back(m);
    gl->painter_.setColorFilter(gl->filterStack_.back().data());
    pushed = true;
  }
};

void GLMountingManager::paint(const ViewTree& tree, const HostView& node, const Mat4& parent,
                              float opacity, float scale) {
  const auto& sv = node.view;
  if (sv.componentName && std::strcmp(sv.componentName, "ModalHostView") == 0) {
    modalsToPaint_.push_back({&tree, &node}); // painted last, above everything
    return;
  }
  const auto& frame = sv.layoutMetrics.frame;
  Mat4 model = mat4Mul(parent, mat4Translate(frame.origin.x * scale, frame.origin.y * scale));

  bool clips = false;
  float clipRadii[4]{}, clipBorders[4]{}; // for a rounded clip of the children
  FilterScope filterScope{this};
  if (sv.props) {
    const auto& props = static_cast<const ViewProps&>(*sv.props);
    const DirectProps* dp = nullptr;
    if (auto it = direct_.find(sv.tag); it != direct_.end()) dp = &it->second;
    opacity *= (dp && dp->opacity) ? *dp->opacity : props.opacity;
    if (!props.filter.empty()) {
      const SharedColor& bg = (dp && dp->backgroundColor) ? *dp->backgroundColor : props.backgroundColor;
      const BorderMetrics fbm = props.resolveBorderMetrics(sv.layoutMetrics);
      const auto& fw = fbm.borderWidths;
      const bool bordered = (fw.left > 0 || fw.top > 0 || fw.right > 0 || fw.bottom > 0) &&
          toRGBA(fbm.borderColors.top ? fbm.borderColors.top : fbm.borderColors.left).a > 0;
      filterScope.push(props.filter, opacity, scale, toRGBA(bg).a > 0 || bordered);
    }
    if (opacity <= 0.001f) return;
    const Transform& transform = (dp && dp->transform) ? *dp->transform : props.transform;
    if (transform != Transform::Identity()) {
      // resolveTransform's matrix (transformOrigin included) is about the view's centre, the
      // anchor of an iOS / Android layer: applied about the top-left corner, a rotation orbits.
      Transform t = BaseViewProps::resolveTransform(sv.layoutMetrics.frame.size, transform, props.transformOrigin);
      Mat4 m;
      for (int i = 0; i < 16; ++i) m[i] = static_cast<float>(t.matrix[i]);
      m[12] *= scale;
      m[13] *= scale;
      float cx = frame.size.width * scale / 2, cy = frame.size.height * scale / 2;
      model = mat4Mul(mat4Mul(mat4Mul(model, mat4Translate(cx, cy)), m), mat4Translate(-cx, -cy));
    }
    BorderMetrics bm = props.resolveBorderMetrics(sv.layoutMetrics);
    BoxStyle box;
    box.width = frame.size.width * scale;
    box.height = frame.size.height * scale;
    box.fill = toRGBA((dp && dp->backgroundColor) ? *dp->backgroundColor : props.backgroundColor);
    box.border = toRGBA(bm.borderColors.top ? bm.borderColors.top : bm.borderColors.left);
    const auto& r = bm.borderRadii;
    box.radii[0] = r.topLeft.horizontal * scale;
    box.radii[1] = r.topRight.horizontal * scale;
    box.radii[2] = r.bottomRight.horizontal * scale;
    box.radii[3] = r.bottomLeft.horizontal * scale;
    const auto& w = bm.borderWidths;
    box.borderWidths[0] = w.left * scale;
    box.borderWidths[1] = w.top * scale;
    box.borderWidths[2] = w.right * scale;
    box.borderWidths[3] = w.bottom * scale;
    box.opacity = opacity;
    clips = props.getClipsContentToBounds();
    std::copy(box.radii, box.radii + 4, clipRadii);
    std::copy(box.borderWidths, box.borderWidths + 4, clipBorders);
    // Outside the current clip (off screen, scrolled out of a ScrollView): nothing of this view
    // shows; nor of its children when it clips them or has none (else they may overflow into view).
    // (a video surface is always placed: its window must follow it off screen too)
    bool visible = !outsideClip(model, box.width, box.height) ||
                   std::strcmp(sv.componentName, "WebOSVideoSurface") == 0;
    if (!visible) {
      cullCount_++;
      // an image within a screen of the visible area starts loading, so it is ready when scrolled in
      if (std::strcmp(sv.componentName, "Image") == 0 && !outsideClip(model, box.width, box.height, float(fbWidth_))) {
        const auto& ip = static_cast<const ImageProps&>(*sv.props);
        if (!ip.sources.empty() && !ip.sources.front().uri.empty())
          images_.get(ip.sources.front().uri, imageBoxW(sv, model, ip, scale), imageBoxH(sv, model, ip, scale), false);
      }
      if (clips || node.children.empty()) return;
    }
    if (visible) {
      float elevation = std::strcmp(sv.componentName, "View") == 0
          ? float(static_cast<const WebOSViewProps&>(*sv.props).elevation) : 0.0f;
      paintBox(props, model, box, scale, elevation);
    }
    if (!visible) {
    } else if (sv.state && std::strcmp(sv.componentName, "Paragraph") == 0) paintParagraph(sv, model, opacity, scale);
    else if (std::strcmp(sv.componentName, "Image") == 0) paintImage(sv, model, box.radii, opacity, scale);
    else if (std::strcmp(sv.componentName, "WebOSTextInput") == 0) paintTextInput(sv, model, opacity, scale);
    else if (std::strcmp(sv.componentName, "LottieAnimationView") == 0) paintLottie(sv, model, box.radii, opacity, scale);
    else if (std::strcmp(sv.componentName, "WebOSWebView") == 0) {
      webviews_.setPointScale(scale);
      webviews_.paint(sv.tag, painter_, model, box.width, box.height, opacity, focus_.focused() == sv.tag,
                      [&](float x, float y, float w, float h) { pushClip(x, y, w, h); }, [&] { popClip(); });
    }
    else if (std::strcmp(sv.componentName, "WebOSSvgView") == 0) paintSvg(tree, node, model, box.radii, opacity, scale);
    else if (std::strcmp(sv.componentName, "WebOSVideoSurface") == 0) {
      // the video plane shows through here; keep its window over this view
      painter_.punchHole(model, box.width, box.height, box.radii);
      if (auto it = videos_.find(sv.tag); it != videos_.end()) {
        auto& v = it->second;
        const auto& vp = static_cast<const WebOSVideoSurfaceProps&>(*sv.props);
        int x = int(std::lround(model[12] / scale)), y = int(std::lround(model[13] / scale));
        int w = int(std::lround(frame.size.width)), h = int(std::lround(frame.size.height));
        VideoPlane::Fit fit = VideoPlane::fitFromString(vp.resizeMode);
        bool changed = x != v.x || y != v.y || w != v.w || h != v.h || vp.sourceWidth != v.srcW ||
                       vp.sourceHeight != v.srcH || vp.mediaSlot != v.mediaSlot || fit != v.fit;
        if (changed && vp.sourceWidth > 0 && vp.sourceHeight > 0) {
          v.x = x; v.y = y; v.w = w; v.h = h; v.srcW = vp.sourceWidth; v.srcH = vp.sourceHeight; v.mediaSlot = vp.mediaSlot;
          v.fit = fit;
          placeVideo(v);
          // This placement reaches the compositor before the frame that clears the hole is
          // presented; webOS 6 then keeps the video hidden until it is placed again (found by
          // flutter-webos legacy). Place it again once the hole is on screen.
          v.replaceAt = {lastTick_ + 0.3, lastTick_ + 1.0};
        }
      }
    }
  }

  Mat4 childModel = model;
  if (auto it = scrollers_.find(sv.tag); it != scrollers_.end()) {
    clips = true; // a ScrollView always clips its content
    childModel = mat4Mul(model, mat4Translate(-it->second.offset.x * scale, -it->second.offset.y * scale));
  }
  // Axis-aligned clip: the frame's box on screen (exact under translation and scale; around a
  // rotated view, its bounding box). Rounded and rotated clips would need the stencil.
  if (clips) {
    float w = frame.size.width * scale, h = frame.size.height * scale;
    float xs[4] = {0, w, 0, w}, ys[4] = {0, 0, h, h};
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < 4; ++i) {
      float x = model[0] * xs[i] + model[4] * ys[i] + model[12], y = model[1] * xs[i] + model[5] * ys[i] + model[13];
      x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
    }
    // With corner radii (and not rotated): the children are cut to the rounded padding box, as
    // in CSS (inside the border, whose inner radii are the outer ones less its widths).
    bool axisAligned = std::abs(model[1]) < 1e-4f && std::abs(model[4]) < 1e-4f;
    if (axisAligned && (clipRadii[0] > 0 || clipRadii[1] > 0 || clipRadii[2] > 0 || clipRadii[3] > 0)) {
      float sx = model[0], sy = model[5]; // the view's scale on screen
      const float* bw = clipBorders; // left, top, right, bottom (px, before the view's scale)
      float round[8] = {x0 + bw[0] * sx, y0 + bw[1] * sy, (w - bw[0] - bw[2]) * sx, (h - bw[1] - bw[3]) * sy,
                        std::max(0.0f, clipRadii[0] - std::max(bw[0], bw[1])) * sx,
                        std::max(0.0f, clipRadii[1] - std::max(bw[2], bw[1])) * sx,
                        std::max(0.0f, clipRadii[2] - std::max(bw[2], bw[3])) * sx,
                        std::max(0.0f, clipRadii[3] - std::max(bw[0], bw[3])) * sx};
      pushClip(x0, y0, x1 - x0, y1 - y0, round);
    } else {
      pushClip(x0, y0, x1 - x0, y1 - y0);
    }
  }
  // an <svg>'s children are its document's elements, drawn with it (paintSvg)
  if (std::strcmp(sv.componentName, "WebOSSvgView") != 0) {
    const bool ghosts = !ghosts_.empty();
    size_t i = 0;
    for (Tag child : node.children) {
      if (ghosts) paintGhosts(sv.tag, i, false, childModel, opacity, scale);
      if (const HostView* c = tree.find(child)) paint(tree, *c, childModel, opacity, scale);
      ++i;
    }
    if (ghosts) paintGhosts(sv.tag, i, true, childModel, opacity, scale);
  }
  if (clips) popClip();
}

// CSS colour stops -> at most kMaxStops positions in 0..1 of `length` (px): a missing first is 0,
// a missing last 1, missing ones between are spread evenly, none goes back before the one before.
// A stop without a colour (0) is taken as transparent black: see below.
static void resolveStops(const std::vector<ColorStop>& in, float length, float scale, GradientStyle& g) {
  std::vector<std::pair<RGBA, std::optional<float>>> stops;
  for (const auto& s : in) {
    // A colour of 0 is both "no colour" (a CSS hint) and transparent black (rgba(0,0,0,0),
    // `transparent`): taken as the latter, the common one (toRGBA gives {0,0,0,0}).
    std::optional<float> p;
    if (s.position.unit == UnitType::Percent) p = s.position.value / 100.0f;
    else if (s.position.unit == UnitType::Point && length > 0) p = s.position.value * scale / length;
    stops.push_back({toRGBA(s.color), p});
  }
  if (stops.empty()) { g.count = 0; return; }
  if (!stops.front().second) stops.front().second = 0.0f;
  if (stops.size() > 1 && !stops.back().second) stops.back().second = 1.0f;
  float maxSoFar = *stops.front().second;
  for (auto& s : stops)
    if (s.second) s.second = maxSoFar = std::max(maxSoFar, *s.second);
  for (size_t i = 1; i < stops.size(); ++i) {
    if (stops[i].second) continue;
    size_t j = i;
    while (!stops[j].second) ++j; // the last one is set
    float a = *stops[i - 1].second, b = *stops[j].second;
    for (size_t k = i; k < j; ++k) stops[k].second = a + (b - a) * float(k - i + 1) / float(j - i + 1);
    i = j;
  }
  if (stops.size() > size_t(GradientStyle::kMaxStops)) {
    static bool warned = false;
    if (!warned) std::printf("[gradient] more than %d colour stops: the rest are dropped\n", GradientStyle::kMaxStops);
    warned = true;
    stops.resize(GradientStyle::kMaxStops);
  }
  g.count = int32_t(stops.size());
  for (size_t i = 0; i < stops.size(); ++i) {
    g.colors[i] = stops[i].first;
    g.stops[i] = *stops[i].second;
  }
}

static bool toGradient(const BackgroundImage& image, float w, float h, float scale, GradientStyle& g) {
  auto res = [scale](const ValueUnit& v, float ref) {
    return v.unit == UnitType::Point ? v.value * scale : v.unit == UnitType::Percent ? v.value * ref / 100.0f : 0.0f;
  };
  if (const auto* lin = std::get_if<LinearGradient>(&image)) {
    float deg = 180;
    if (const auto* a = std::get_if<Float>(&lin->direction)) deg = float(*a);
    else {
      // the corner keywords: the line is perpendicular to the diagonal between the other corners
      float c = float(std::atan2(h, w) * 180 / M_PI);
      switch (std::get<GradientKeyword>(lin->direction)) {
        case GradientKeyword::ToTopRight: deg = c; break;
        case GradientKeyword::ToBottomRight: deg = 180 - c; break;
        case GradientKeyword::ToBottomLeft: deg = 180 + c; break;
        case GradientKeyword::ToTopLeft: deg = 360 - c; break;
      }
    }
    float th = float(deg * M_PI / 180), sx = std::sin(th), cy = -std::cos(th);
    float length = std::abs(w * sx) + std::abs(h * cy);
    if (length <= 0) return false;
    g.radial = 0;
    g.geom[0] = sx; g.geom[1] = cy; g.geom[2] = 1 / length; g.geom[3] = 0;
    resolveStops(lin->colorStops, length, scale, g);
    return g.count > 0;
  }
  const auto& rad = std::get<RadialGradient>(image);
  const auto& pos = rad.position;
  float cx = pos.left ? res(*pos.left, w) : pos.right ? w - res(*pos.right, w) : w / 2;
  float cy = pos.top ? res(*pos.top, h) : pos.bottom ? h - res(*pos.bottom, h) : h / 2;
  float nearX = std::min(std::abs(cx), std::abs(w - cx)), farX = std::max(std::abs(cx), std::abs(w - cx));
  float nearY = std::min(std::abs(cy), std::abs(h - cy)), farY = std::max(std::abs(cy), std::abs(h - cy));
  bool circle = rad.shape == RadialGradientShape::Circle;
  float rx = 0, ry = 0;
  using K = RadialGradientSize::SizeKeyword;
  if (const auto* k = std::get_if<K>(&rad.size.value)) {
    switch (*k) {
      case K::ClosestSide: rx = nearX; ry = nearY; if (circle) rx = ry = std::min(nearX, nearY); break;
      case K::FarthestSide: rx = farX; ry = farY; if (circle) rx = ry = std::max(farX, farY); break;
      case K::ClosestCorner:
        if (circle) rx = ry = std::hypot(nearX, nearY);
        else { rx = nearX * float(M_SQRT2); ry = nearY * float(M_SQRT2); }
        break;
      case K::FarthestCorner:
        if (circle) rx = ry = std::hypot(farX, farY);
        else { rx = farX * float(M_SQRT2); ry = farY * float(M_SQRT2); }
        break;
    }
  } else {
    const auto& d = std::get<RadialGradientSize::Dimensions>(rad.size.value);
    rx = res(d.x, w);
    ry = circle ? rx : res(d.y, h);
  }
  rx = std::max(rx, 0.01f);
  ry = std::max(ry, 0.01f);
  g.radial = 1;
  g.geom[0] = cx; g.geom[1] = cy; g.geom[2] = 1 / rx; g.geom[3] = 1 / ry;
  resolveStops(rad.colorStops, rx, scale, g);
  return g.count > 0;
}

void GLMountingManager::paintBox(const ViewProps& props, const Mat4& model, const BoxStyle& box, float scale,
                                 float elevation) {
  const float w = box.width, h = box.height;
  bool hasBorder = box.border.a > 0 && (box.borderWidths[0] > 0 || box.borderWidths[1] > 0 ||
                                        box.borderWidths[2] > 0 || box.borderWidths[3] > 0);
  auto shadowOf = [&](float dx, float dy, float spread, float blur, const SharedColor& color, ShadowStyle::Mode mode) {
    ShadowStyle s;
    s.mode = mode;
    float sp = mode == ShadowStyle::Inset ? -spread : spread; // an inset shadow's shape shrinks
    s.rect[0] = dx - sp; s.rect[1] = dy - sp; s.rect[2] = w + 2 * sp; s.rect[3] = h + 2 * sp;
    for (int i = 0; i < 4; ++i) {
      s.radii[i] = std::max(0.0f, box.radii[i] + (box.radii[i] > 0 ? sp : 0));
      s.boxRadii[i] = box.radii[i];
    }
    s.radii[0] = std::min(s.radii[0], std::min(s.rect[2], s.rect[3]) / 2); // a shrunk shape keeps sane radii
    for (int i = 1; i < 4; ++i) s.radii[i] = std::min(s.radii[i], std::max(0.0f, std::min(s.rect[2], s.rect[3]) / 2));
    s.box[2] = w; s.box[3] = h;
    s.color = color ? toRGBA(color) : RGBA{0, 0, 0, 1};
    s.sigma = blur / 2;
    s.opacity = box.opacity;
    painter_.drawShadow(model, s);
  };
  // filter: drop-shadow() of a view with a background or border: its box's shadow
  if (box.fill.a > 0 || hasBorder)
    for (const auto& f : props.filter)
      if (f.type == FilterType::DropShadow && std::holds_alternative<DropShadowParams>(f.parameters)) {
        const auto& d = std::get<DropShadowParams>(f.parameters);
        ShadowStyle s;
        s.mode = ShadowStyle::Plain;
        s.rect[0] = d.offsetX * scale; s.rect[1] = d.offsetY * scale; s.rect[2] = w; s.rect[3] = h;
        std::copy(box.radii, box.radii + 4, s.radii);
        s.box[2] = w; s.box[3] = h;
        s.color = d.color ? toRGBA(d.color) : RGBA{0, 0, 0, 1};
        s.sigma = d.standardDeviation * scale;
        s.opacity = box.opacity;
        painter_.drawShadow(model, s);
      }
  // outer shadows: the first listed on top
  for (auto it = props.boxShadow.rbegin(); it != props.boxShadow.rend(); ++it)
    if (!it->inset)
      shadowOf(it->offsetX * scale, it->offsetY * scale, it->spreadDistance * scale, it->blurRadius * scale, it->color,
               ShadowStyle::Outer);
  // Android's elevation, as Android casts it: only from a view with a background (its outline),
  // and not when the view sets boxShadow or iOS's shadow* (an app styled for both platforms).
  // Two shadows, in shadowColor when set: an ambient one around the view, and a key one from a
  // light above the top of the screen, so its offset grows the lower the view sits (as Android's
  // spot shadow; the light's height is Android's 600 dp, our 1080-point screen being 540 dp).
  if (elevation > 0 && box.fill.a > 0 && props.boxShadow.empty() && props.shadowOpacity <= 0) {
    const float e = elevation * scale;
    const float centreY = model[13] + model[5] * h / 2; // screen pixels
    const float screenH = float(fbHeight_) > 0 ? float(fbHeight_) : 1080 * scale;
    const float lightZ = 1200 * scale;                    // 600 dp at 2 px a dp
    RGBA c = props.shadowColor ? toRGBA(props.shadowColor) : RGBA{0, 0, 0, 1};
    auto cast = [&](float dy, float blur, float alpha) {
      ShadowStyle s;
      s.mode = ShadowStyle::Outer;
      s.rect[0] = 0; s.rect[1] = dy; s.rect[2] = w; s.rect[3] = h;
      std::copy(box.radii, box.radii + 4, s.radii);
      std::copy(box.radii, box.radii + 4, s.boxRadii);
      s.box[2] = w; s.box[3] = h;
      s.color = c;
      s.color.a *= alpha;
      s.sigma = blur / 2;
      s.opacity = box.opacity;
      painter_.drawShadow(model, s);
    };
    cast(e * 0.25f, e * 0.6f, 0.12f);                                       // ambient
    cast(e * 2 * std::clamp(centreY / screenH, 0.0f, 1.0f) * screenH / lightZ + e * 0.15f,
         e * 1.4f, 0.28f);                                                  // key
  }
  // iOS's shadow*: follows a view with a background or border (a layer's content), not cut by it
  if (props.shadowOpacity > 0 && (box.fill.a > 0 || hasBorder)) {
    RGBA c = props.shadowColor ? toRGBA(props.shadowColor) : RGBA{0, 0, 0, 1};
    c.a *= std::min(1.0f, float(props.shadowOpacity));
    ShadowStyle s;
    s.mode = ShadowStyle::Plain;
    s.rect[0] = props.shadowOffset.width * scale; s.rect[1] = props.shadowOffset.height * scale;
    s.rect[2] = w; s.rect[3] = h;
    std::copy(box.radii, box.radii + 4, s.radii);
    s.box[2] = w; s.box[3] = h;
    s.color = c;
    s.sigma = props.shadowRadius * scale; // iOS's radius ~ CSS blur 2x
    s.opacity = box.opacity;
    painter_.drawShadow(model, s);
  }
  bool layered = !props.backgroundImage.empty() || std::any_of(props.boxShadow.begin(), props.boxShadow.end(),
                                                                [](const BoxShadow& b) { return b.inset; });
  if (!layered) { // the common case: one call
    if (box.fill.a > 0 || hasBorder) painter_.drawBox(model, box);
    return;
  }
  BoxStyle fill = box;
  fill.border = {};
  std::fill(std::begin(fill.borderWidths), std::end(fill.borderWidths), 0.0f);
  if (fill.fill.a > 0) painter_.drawBox(model, fill);
  // background images: the first listed on top; layer i takes the i-th backgroundSize, Position
  // and Repeat, cycling through shorter lists (CSS). Gradients have no size of their own: auto,
  // cover and contain are the box.
  for (size_t i = props.backgroundImage.size(); i-- > 0;) {
    float tile[4] = {0, 0, w, h};
    bool tiled = false;
    auto res = [scale](const ValueUnit& v, float ref) {
      return v.unit == UnitType::Point ? v.value * scale : v.unit == UnitType::Percent ? v.value * ref / 100.0f : 0.0f;
    };
    if (!props.backgroundSize.empty()) {
      const auto& bs = props.backgroundSize[i % props.backgroundSize.size()];
      if (const auto* lp = std::get_if<BackgroundSizeLengthPercentage>(&bs)) {
        if (const auto* x = std::get_if<ValueUnit>(&lp->x)) tile[2] = res(*x, w);
        if (const auto* y = std::get_if<ValueUnit>(&lp->y)) tile[3] = res(*y, h);
        tiled = true;
      }
    }
    BackgroundRepeat rep;
    if (!props.backgroundRepeat.empty()) rep = props.backgroundRepeat[i % props.backgroundRepeat.size()];
    // round: as many whole tiles as fit best, stretched to fill; space: as repeat (not spaced)
    if (rep.x == BackgroundRepeatStyle::Round && tile[2] > 0) tile[2] = w / std::max(1.0f, std::round(w / tile[2]));
    if (rep.y == BackgroundRepeatStyle::Round && tile[3] > 0) tile[3] = h / std::max(1.0f, std::round(h / tile[3]));
    if (!props.backgroundPosition.empty()) {
      const auto& bp = props.backgroundPosition[i % props.backgroundPosition.size()];
      // percentages place the tile's point at the box's (CSS): (box - tile) * p
      auto at = [&](const ValueUnit& v, float box, float t) {
        return v.unit == UnitType::Percent ? (box - t) * v.value / 100.0f : res(v, box);
      };
      // (left and top default to 0 even when right / bottom are given: those win)
      if (bp.right) tile[0] = w - tile[2] - at(*bp.right, w, tile[2]);
      else if (bp.left) tile[0] = at(*bp.left, w, tile[2]);
      if (bp.bottom) tile[1] = h - tile[3] - at(*bp.bottom, h, tile[3]);
      else if (bp.top) tile[1] = at(*bp.top, h, tile[3]);
      tiled = true;
    }
    if (!props.backgroundRepeat.empty()) tiled = true;
    if (tile[2] <= 0 || tile[3] <= 0) continue;
    GradientStyle g;
    if (!toGradient(props.backgroundImage[i], tile[2], tile[3], scale, g)) continue;
    if (tiled) {
      std::copy(tile, tile + 4, g.tile);
      g.repeat[0] = rep.x == BackgroundRepeatStyle::NoRepeat ? 0.0f : 1.0f;
      g.repeat[1] = rep.y == BackgroundRepeatStyle::NoRepeat ? 0.0f : 1.0f;
    }
    painter_.drawGradient(model, w, h, box.radii, g, box.opacity);
  }
  for (auto it = props.boxShadow.rbegin(); it != props.boxShadow.rend(); ++it)
    if (it->inset)
      shadowOf(it->offsetX * scale, it->offsetY * scale, it->spreadDistance * scale, it->blurRadius * scale, it->color,
               ShadowStyle::Inset);
  if (hasBorder) {
    BoxStyle border = box;
    border.fill = {};
    painter_.drawBox(model, border);
  }
}

// The axis-aligned box a w x h view (pixels) covers on screen under `model` (2D part), against the
// innermost clip, or the framebuffer.
bool GLMountingManager::outsideClip(const Mat4& m, float w, float h, float margin) const {
  float xs[4] = {0, w, 0, w}, ys[4] = {0, 0, h, h};
  float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
  for (int i = 0; i < 4; ++i) {
    float x = m[0] * xs[i] + m[4] * ys[i] + m[12], y = m[1] * xs[i] + m[5] * ys[i] + m[13];
    x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
  }
  float cx = 0, cy = 0, cw = float(fbWidth_), ch = float(fbHeight_);
  if (!clipStack_.empty()) { const auto& c = clipStack_.back(); cx = c.x; cy = c.y; cw = c.w; ch = c.h; }
  return x1 <= cx - margin || y1 <= cy - margin || x0 >= cx + cw + margin || y0 >= cy + ch + margin;
}

void GLMountingManager::pushClip(float x, float y, float w, float h, const float* rounded) {
  ClipRect r{x, y, w, h};
  if (!clipStack_.empty()) {
    const auto& p = clipStack_.back();
    float x0 = std::max(r.x, p.x), y0 = std::max(r.y, p.y);
    float x1 = std::min(r.x + r.w, p.x + p.w), y1 = std::min(r.y + r.h, p.y + p.h);
    r = {x0, y0, std::max(0.0f, x1 - x0), std::max(0.0f, y1 - y0)};
    std::copy(p.round, p.round + 8, r.round); // an outer rounded clip still applies
  }
  if (rounded) std::copy(rounded, rounded + 8, r.round); // (the innermost one only)
  clipStack_.push_back(r);
  applyClip();
}

void GLMountingManager::popClip() {
  clipStack_.pop_back();
  applyClip();
}

void GLMountingManager::applyClip() {
  if (clipStack_.empty()) {
    painter_.setScissor(0, 0, -1, -1);
    painter_.setRoundClip(nullptr, nullptr);
    return;
  }
  const auto& r = clipStack_.back();
  painter_.setScissor(int(std::floor(r.x)), int(std::floor(r.y)), int(std::ceil(r.w)), int(std::ceil(r.h)));
  painter_.setRoundClip(r.round, r.round + 4);
}

// ---- ScrollView: the platform owns the content offset (Fabric leaves it to the host) ----

void GLMountingManager::collectScrollers(const ViewTree& tree, const HostView& node, std::unordered_map<Tag, bool>& seen) {
  const auto& sv = node.view;
  if (sv.componentName && std::strcmp(sv.componentName, "ScrollView") == 0) {
    auto& sc = scrollers_[sv.tag];
    sc.view = sv;
    sc.viewport = sv.layoutMetrics.frame.size;
    Size content{0, 0};
    for (Tag c : node.children)
      if (const HostView* ch = tree.find(c)) {
        const auto& f = ch->view.layoutMetrics.frame;
        content.width = std::max(content.width, f.origin.x + f.size.width);
        content.height = std::max(content.height, f.origin.y + f.size.height);
      }
    sc.content = content;
    auto clampTo = [&](Point p) {
      return Point{std::clamp(p.x, Float(0), std::max(Float(0), content.width - sc.viewport.width)),
                   std::clamp(p.y, Float(0), std::max(Float(0), content.height - sc.viewport.height))};
    };
    sc.target = clampTo(sc.target);
    sc.offset = clampTo(sc.offset);
    seen[sv.tag] = true;
  }
  for (Tag c : node.children)
    if (const HostView* ch = tree.find(c)) collectScrollers(tree, *ch, seen);
}

void GLMountingManager::refreshScrollers() {
  std::unordered_map<Tag, bool> seen;
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) collectScrollers(*tree, *root, seen);
  for (auto it = scrollers_.begin(); it != scrollers_.end();)
    it = seen.count(it->first) ? std::next(it) : scrollers_.erase(it);
}

ScrollOffsets GLMountingManager::targetOffsets() const {
  ScrollOffsets o;
  for (const auto& [tag, sc] : scrollers_) o[tag] = sc.target;
  return o;
}

void GLMountingManager::setScrollTarget(Scroller& sc, Point t, bool animated) {
  t.x = std::clamp(t.x, Float(0), std::max(Float(0), sc.content.width - sc.viewport.width));
  t.y = std::clamp(t.y, Float(0), std::max(Float(0), sc.content.height - sc.viewport.height));
  if (t.x != sc.target.x || t.y != sc.target.y) focusStale_ = true;
  sc.target = t;
  if (!animated) {
    sc.offset = t;
    emitScroll(sc);
  }
}

void GLMountingManager::revealInScrollers(const std::vector<ScrollAncestor>& chain, Rect item) {
  // innermost first; keep a margin so the next item peeks in, as TV launchers do
  for (auto a = chain.rbegin(); a != chain.rend(); ++a) {
    auto it = scrollers_.find(a->tag);
    if (it == scrollers_.end()) continue;
    auto& sc = it->second;
    const Rect& vp = a->viewport;
    Point t = sc.target;
    const Float mx = std::min(Float(96), vp.size.width * Float(0.1)), my = std::min(Float(96), vp.size.height * Float(0.1));
    Float relX = item.origin.x - vp.origin.x, relY = item.origin.y - vp.origin.y;
    if (relX < mx) t.x += relX - mx;
    else if (relX + item.size.width > vp.size.width - mx) t.x += relX + item.size.width - (vp.size.width - mx);
    if (relY < my) t.y += relY - my;
    else if (relY + item.size.height > vp.size.height - my) t.y += relY + item.size.height - (vp.size.height - my);
    Point before = sc.target;
    setScrollTarget(sc, t, true);
    // the item moves with this scroller: shift it for the outer ones
    item.origin.x -= sc.target.x - before.x;
    item.origin.y -= sc.target.y - before.y;
  }
}

void GLMountingManager::emitScroll(const Scroller& sc) {
  if (!sc.view.eventEmitter) return;
  ScrollEvent ev;
  ev.contentOffset = sc.offset;
  ev.contentSize = sc.content;
  ev.containerSize = sc.viewport;
  ev.zoomScale = 1;
  std::static_pointer_cast<const ScrollViewEventEmitter>(sc.view.eventEmitter)->onScroll(ev);
}

void GLMountingManager::placeVideo(const VideoSurface& v) {
  VideoPlane::setWindow(v.windowId, v.srcW, v.srcH, v.x, v.y, v.w, v.h, v.fit);
  if (v.mediaSlot >= 0) {
    // NDL before webOS 5 takes a rectangle only (no source crop): cover shows the whole picture
    auto fit = v.fit == VideoPlane::Fit::Cover ? VideoPlane::Fit::Contain : v.fit;
    auto p = VideoPlane::fit(fit, v.srcW, v.srcH, v.x, v.y, v.w, v.h);
    ndlPlaceVideo(v.mediaSlot, p.x, p.y, p.w, p.h);
  }
}

// Live regions (accessibilityLiveRegion polite / assertive, aria-live), as TalkBack follows them:
// when one's text changes, it is said (assertive interrupts, polite waits its turn); its text when
// it first appears is not. Followed only while Audio Guidance is on.
void GLMountingManager::speakLiveRegions() {
  if (!speechOn_ || !speechOn_()) { liveText_.clear(); return; }
  std::unordered_map<Tag, std::string> now;
  for (auto& [sid, tree] : trees_)
    for (const auto& [tag, v] : tree->views()) {
      if (!v.view.props) continue;
      const auto& p = static_cast<const ViewProps&>(*v.view.props);
      if (p.accessibilityLiveRegion == AccessibilityLiveRegion::None) continue;
      std::string text = textForSpeech(*tree, tag);
      auto was = liveText_.find(tag);
      if (was != liveText_.end() && was->second != text && !text.empty())
        speak_(text, p.accessibilityLiveRegion == AccessibilityLiveRegion::Assertive);
      now.emplace(tag, std::move(text));
    }
  liveText_ = std::move(now);
}

void GLMountingManager::speakFocus() {
  if (!speak_) return;
  // an Alert owns the remote while it shows: its title and message, then its focused button
  if (long k = dialog_.speechKey(); k != spokenDialog_) {
    bool intro = k >= 0 && k / 1000 != spokenDialog_ / 1000;
    spokenDialog_ = k;
    if (k >= 0) { speak_(dialog_.speech(intro), true); return; }
    spokenFocus_ = -1; // closed: the view focused under it again
  }
  if (spokenDialog_ >= 0) return;
  Tag f = focus_.focused();
  const bool mounted = std::exchange(mountedSinceSpeech_, false);
  if (mounted) speakLiveRegions();
  if (f == spokenFocus_ && !mounted) return;
  const bool moved = f != spokenFocus_;
  spokenFocus_ = f;
  if (f < 0) return;
  for (auto& [sid, tree] : trees_)
    if (tree->find(f)) {
      std::string state = stateForSpeech(*tree, f);
      std::string content = contentForSpeech(*tree, f);
      if (moved) {
        std::string text = describeForSpeech(*tree, f);
        if (!text.empty()) speak_(text, true);
      } else {
        // under focus: a new state ("checked"; a text that changes with it, such as a check
        // mark, is not said again), else a new text or value ("Pause" after OK on "Play", a
        // slider's "8 of 10")
        if (state != spokenState_ && !state.empty()) speak_(state, true);
        else if (content != spokenContent_ && !content.empty()) speak_(content, true);
      }
      spokenState_ = state;
      spokenContent_ = content;
      return;
    }
}

bool GLMountingManager::tick(double now) {
  double dt = lastTick_ > 0 ? std::min(0.1, now - lastTick_) : 1.0 / 60;
  lastTick_ = now;
  bool moving = false;
  speakFocus(); // focus moved since the last frame (a key, a pointer, a mount)
  for (size_t i = ghosts_.size(); i-- > 0;)
    if (now > ghosts_[i].deadline) {
      std::fprintf(stderr, "[ghost] %d: no exiting animation frames from JS, dropped\n", ghosts_[i].root);
      dropGhost(i);
      moving = true;
    }
  if (editorDirty_) { editorDirty_ = false; moving = true; }
  if (lottie_.tick(now)) moving = true; // a playing animation's next frame
  if (webviews_.tick()) moving = true;  // a page's new frame; its events to JS
  if (webEditing_ >= 0 && (focus_.focused() != webEditing_ || !webviews_.has(webEditing_))) endEditing(false);
  for (auto& [tag, v] : videos_) { // delayed re-placements of video windows (no repaint needed)
    for (auto it = v.replaceAt.begin(); it != v.replaceAt.end();) {
      if (now < *it) { ++it; continue; }
      placeVideo(v);
      it = v.replaceAt.erase(it);
    }
  }
  if (pan_ != panTarget_) { // keyboard pan, ~200 ms ease-out like scrolling
    float d = panTarget_ - pan_;
    pan_ = std::abs(d) < 0.5f ? panTarget_ : pan_ + d * float(std::min(1.0, dt * 14));
    moving = true;
  }
  if (editing_ >= 0) { // caret blink: repaint only when the phase flips
    bool on = std::fmod(now - caretEpoch_, 1.06) < 0.53;
    if (on != caretOn_) { caretOn_ = on; moving = true; }
  }
  for (auto& [tag, sc] : scrollers_) {
    Float dx = sc.target.x - sc.offset.x, dy = sc.target.y - sc.offset.y;
    if (dx == 0 && dy == 0) continue;
    Float k = Float(std::min(1.0, dt * 14)); // ~200 ms ease-out
    if (std::abs(dx) < 0.5f && std::abs(dy) < 0.5f) sc.offset = sc.target;
    else sc.offset = {sc.offset.x + dx * k, sc.offset.y + dy * k};
    emitScroll(sc);
    moving = true;
  }
  return moving;
}

} // namespace rnwebos

namespace rnwebos {

const TextLayoutResult& GLMountingManager::paragraphLayout(const ShadowView& sv, float width, float scale) {
  auto& c = layouts_[sv.tag];
  c.usedFrame = frameNo_;
  if (c.state != sv.state || c.width != width || c.scale != scale) {
    const auto& data = std::static_pointer_cast<const ConcreteState<ParagraphState>>(sv.state)->getData();
    c.layout = layoutParagraph(data.attributedString, data.paragraphAttributes, width, scale);
    c.state = sv.state;
    c.width = width;
    c.scale = scale;
  }
  return c.layout;
}

// textShadow*: the glyphs again, under the text, offset, in the shadow's colour and blurred by
// its radius; one batch per radius (a paragraph's spans may differ). As on iOS, a shadow needs
// an offset or a radius, and its colour defaults to black at a third.
struct TextShadows {
  std::vector<std::pair<float, std::vector<GLPainter::GlyphQuad>>> batches;
  void add(const TextAttributes& a, const GLPainter::GlyphQuad& q, float scale) {
    const float radius = std::isnan(a.textShadowRadius) ? 0 : std::max<float>(0, a.textShadowRadius);
    if (!a.textShadowOffset && radius == 0) return;
    RGBA sc = a.textShadowColor ? toRGBA(a.textShadowColor) : RGBA{0, 0, 0, 1.0f / 3};
    sc.a *= q.color.a; // a translucent text casts a lighter shadow
    if (sc.a <= 0) return;
    const Size off = a.textShadowOffset.value_or(Size{});
    auto it = std::find_if(batches.begin(), batches.end(), [&](auto& b) { return b.first == radius; });
    if (it == batches.end()) it = batches.insert(batches.end(), {radius, {}});
    it->second.push_back({q.face, q.glyph, q.pixelSize, q.x + float(off.width) * scale, q.y + float(off.height) * scale, sc});
  }
  void draw(GLPainter& painter, const Mat4& model, float opacity, float scale) const {
    for (const auto& [radius, sq] : batches) {
      const bool blur = radius * scale >= 1; // the radius is a CSS-like blur radius (sigma: half)
      if (blur) painter.pushBlur(radius * scale / 2);
      painter.drawGlyphs(model, sq, opacity);
      if (blur) painter.popBlur();
    }
  }
};

void GLMountingManager::paintParagraph(const ShadowView& sv, const Mat4& model, float opacity, float scale) {
  auto state = std::static_pointer_cast<const ConcreteState<ParagraphState>>(sv.state);
  if (!state) return;
  const ParagraphState& data = state->getData();
  const auto& lm = sv.layoutMetrics;
  const auto& insets = lm.contentInsets;
  float contentWidth = lm.frame.size.width - insets.left - insets.right;
  const auto& layout = paragraphLayout(sv, contentWidth, scale);
  const auto& frags = data.attributedString.getFragments();
  TextAlignment align = TextAlignment::Natural;
  if (!frags.empty() && frags.front().textAttributes.alignment) align = *frags.front().textAttributes.alignment;

  std::vector<GLPainter::GlyphQuad> quads;
  TextShadows shadows;
  for (const auto& line : layout.lines) {
    float dx = 0;
    if (align == TextAlignment::Center) dx = (contentWidth - line.width) / 2;
    else if (alignsRight(align, line.rtl)) dx = contentWidth - line.width;
    for (const auto& g : line.glyphs) {
      const auto& a = frags[g.fragment].textAttributes;
      RGBA c = a.foregroundColor ? toRGBA(a.foregroundColor) : RGBA{0, 0, 0, 1};
      if (!std::isnan(a.opacity)) c.a *= a.opacity;
      quads.push_back({g.face, g.glyph, g.pixelSize, (insets.left + dx + g.x + g.dx) * scale,
                       (insets.top + line.baseline - g.dy) * scale, c});
      shadows.add(a, quads.back(), scale);
    }
  }
  shadows.draw(painter_, model, opacity, scale);
  painter_.drawGlyphs(model, quads, opacity);
}

} // namespace rnwebos

namespace rnwebos {

// The pixels an Image covers on screen (its frame, scaled by its transforms), to decode it no
// bigger; 0 (full size) for resize modes that draw the image at its own size.
static float onScreenScale(const Mat4& m) { return std::max(std::hypot(m[0], m[1]), std::hypot(m[4], m[5])); }
static int imageBoxW(const ShadowView& sv, const Mat4& m, const ImageProps& p, float scale) {
  if (p.resizeMode == ImageResizeMode::Center || p.resizeMode == ImageResizeMode::None) return 0;
  return std::max(1, int(std::ceil(sv.layoutMetrics.frame.size.width * scale * onScreenScale(m))));
}
static int imageBoxH(const ShadowView& sv, const Mat4& m, const ImageProps& p, float scale) {
  if (p.resizeMode == ImageResizeMode::Center || p.resizeMode == ImageResizeMode::None) return 0;
  return std::max(1, int(std::ceil(sv.layoutMetrics.frame.size.height * scale * onScreenScale(m))));
}

void GLMountingManager::paintImage(const ShadowView& sv, const Mat4& model, const float radii[4], float opacity,
                                   float scale) {
  const auto& props = static_cast<const ImageProps&>(*sv.props);
  if (props.sources.empty() || props.sources.front().uri.empty()) return;
  const std::string& uri = props.sources.front().uri;
  const ImageTexture& tex = images_.get(uri, imageBoxW(sv, model, props, scale), imageBoxH(sv, model, props, scale));

  // onLoad / onError, once per (view, uri)
  if (tex.state != ImageTexture::State::Loading && sv.eventEmitter) {
    auto& sent = imageEventsSent_[sv.tag];
    if (sent != uri) {
      sent = uri;
      auto emitter = std::static_pointer_cast<const ImageEventEmitter>(sv.eventEmitter);
      if (tex.state == ImageTexture::State::Ready) {
        ImageSource src = props.sources.front();
        src.size = {Float(tex.sourceWidth), Float(tex.sourceHeight)};
        emitter->onLoad(src);
      } else {
        emitter->onError(ImageErrorInfo{.error = tex.error});
      }
      emitter->onLoadEnd();
    }
  }
  if (tex.state != ImageTexture::State::Ready) return;

  const float bw = sv.layoutMetrics.frame.size.width * scale, bh = sv.layoutMetrics.frame.size.height * scale;
  const float iw = float(tex.sourceWidth), ih = float(tex.sourceHeight); // the texture may be smaller
  float dest[4] = {0, 0, bw, bh};
  switch (props.resizeMode) {
    case ImageResizeMode::Cover:
    case ImageResizeMode::Contain: {
      float s = props.resizeMode == ImageResizeMode::Cover ? std::max(bw / iw, bh / ih) : std::min(bw / iw, bh / ih);
      dest[2] = iw * s; dest[3] = ih * s;
      dest[0] = (bw - dest[2]) / 2; dest[1] = (bh - dest[3]) / 2;
      break;
    }
    case ImageResizeMode::Center: {
      float s = std::min(1.0f, std::min(bw / iw, bh / ih)); // like iOS/Android: never upscale
      dest[2] = iw * s; dest[3] = ih * s;
      dest[0] = (bw - dest[2]) / 2; dest[1] = (bh - dest[3]) / 2;
      break;
    }
    case ImageResizeMode::None:
      dest[2] = iw; dest[3] = ih;
      break;
    default: // Stretch, Repeat (repeat drawn stretched for now)
      break;
  }
  painter_.drawImage(model, bw, bh, radii, tex.texture, dest, opacity, tex.version);
}

} // namespace rnwebos

namespace rnwebos {

void GLMountingManager::scrollAt(Point p, float dy) {
  // walk the trees, tracking absolute origins, to find the innermost scroller containing p
  Scroller* bestVertical = nullptr;   // the wheel scrolls vertically when it can (TV convention)
  Scroller* bestHorizontal = nullptr;
  std::function<void(const ViewTree&, const HostView&, Point)> walk = [&](const ViewTree& tree, const HostView& n, Point o) {
    const auto& f = n.view.layoutMetrics.frame;
    Point abs{o.x + f.origin.x, o.y + f.origin.y};
    Point child = abs;
    if (auto it = scrollers_.find(n.view.tag); it != scrollers_.end()) {
      if (p.x >= abs.x && p.y >= abs.y && p.x < abs.x + f.size.width && p.y < abs.y + f.size.height) {
        if (it->second.content.height > it->second.viewport.height + 0.5f) bestVertical = &it->second;
        else if (it->second.content.width > it->second.viewport.width + 0.5f) bestHorizontal = &it->second;
      }
      child.x -= it->second.target.x;
      child.y -= it->second.target.y;
    }
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch, child);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root, {0, 0});
  Scroller* best = bestVertical ? bestVertical : bestHorizontal;
  if (!best) return;
  bool vertical = best == bestVertical;
  Point t = best->target;
  if (vertical) t.y += dy; else t.x += dy;
  setScrollTarget(*best, t, true);
  updateFocus();
}

} // namespace rnwebos

namespace rnwebos {

const HostView* GLMountingManager::findView(Tag tag) const {
  for (const auto& [sid, tree] : trees_)
    if (const HostView* v = tree->find(tag)) return v;
  return nullptr;
}

// Controlled input: JS's `text` wins when it answers our latest change (mostRecentEventCount).
void GLMountingManager::syncEditors() {
  std::vector<Tag> replaced; // text set by JS: the caret goes to its end
  std::unordered_map<Tag, bool> seen;
  for (auto& [tag, ed] : editors_) seen[tag] = false;
  std::function<void(const ViewTree&, const HostView&)> walk = [&](const ViewTree& tree, const HostView& n) {
    if (n.view.componentName && std::strcmp(n.view.componentName, "WebOSTextInput") == 0 && n.view.props) {
      const auto& p = static_cast<const WebOSTextInputProps&>(*n.view.props);
      auto& ed = editors_[n.view.tag];
      if (!ed.initialized || (p.mostRecentEventCount >= ed.eventCount && p.text != ed.text)) {
        ed.text = p.text;
        if (ed.initialized) replaced.push_back(n.view.tag);
        else ed.anchor = ed.caret = cpCount(ed.text);
        ed.initialized = true;
      }
      seen[n.view.tag] = true;
    }
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root);
  for (auto& [tag, alive] : seen)
    if (!alive) {
      if (editing_ == tag) endEditing(false);
      editors_.erase(tag);
    }
  for (Tag t : replaced)
    if (auto it = editors_.find(t); it != editors_.end()) {
      int n = cpCount(it->second.text);
      setSelection(t, n, n);
    }
}

bool GLMountingManager::beginEditingFocused() {
  Tag t = focus_.focused();
  if (t < 0 || !editors_.count(t)) return false;
  beginEditing(t);
  return true;
}

void GLMountingManager::beginEditing(Tag tag) {
  const HostView* v = findView(tag);
  if (!v || !v->view.props) return;
  if (!static_cast<const WebOSTextInputProps&>(*v->view.props).editable) return;
  if (editing_ == tag) return;
  if (editing_ >= 0) endEditing(false);
  editing_ = tag;
  caretEpoch_ = lastTick_;
  caretOn_ = true;
  editorDirty_ = true;
  auto& ed = editors_[tag];
  ed.goalX = -1;
  if (ed.selectionFromJS) setSelection(tag, ed.anchor, ed.caret);
  else setSelection(tag, cpCount(ed.text), cpCount(ed.text));
  ed.selectionFromJS = false;
  if (keyboard_) keyboard_(true);
}

void GLMountingManager::setSelection(Tag tag, int anchor, int caret) {
  auto it = editors_.find(tag);
  if (it == editors_.end()) return;
  auto& ed = it->second;
  const int n = cpCount(ed.text);
  ed.anchor = std::clamp(anchor, 0, n);
  ed.caret = std::clamp(caret, 0, n);
  editorDirty_ = true;
  if (editing_ == tag) { caretEpoch_ = lastTick_; caretOn_ = true; }
  int a = u16Of(ed.text, std::min(ed.anchor, ed.caret)), b = u16Of(ed.text, std::max(ed.anchor, ed.caret));
  if (a == ed.sentStart && b == ed.sentEnd) return;
  ed.sentStart = a;
  ed.sentEnd = b;
  const HostView* v = findView(tag);
  if (v && v->view.eventEmitter)
    std::static_pointer_cast<const WebOSTextInputEventEmitter>(v->view.eventEmitter)->onSelectionChange(a, b);
}

void GLMountingManager::emitChange(Tag tag) {
  editorDirty_ = true;
  const HostView* v = findView(tag);
  auto& ed = editors_[tag];
  ed.eventCount++;
  if (v && v->view.eventEmitter)
    std::static_pointer_cast<const WebOSTextInputEventEmitter>(v->view.eventEmitter)->onChange(ed.text, ed.eventCount);
}

void GLMountingManager::insertText(const std::string& utf8) {
  if (webEditing_ >= 0) { webviews_.typeText(webEditing_, utf8); return; }
  if (editing_ < 0 || utf8.empty()) return;
  replaceSelection(utf8);
}

// The selection becomes utf8 (whole code points, up to maxLength; newlines only when multiline);
// the caret goes after it.
void GLMountingManager::replaceSelection(const std::string& utf8) {
  if (editing_ < 0) return;
  const HostView* v = findView(editing_);
  auto& ed = editors_[editing_];
  const auto* props = v && v->view.props ? &static_cast<const WebOSTextInputProps&>(*v->view.props) : nullptr;
  const int maxLength = props ? props->maxLength : 0;
  const bool multiline = props && props->multiline;
  const int lo = std::min(ed.anchor, ed.caret), hi = std::max(ed.anchor, ed.caret);
  int count = cpCount(ed.text) - (hi - lo);
  std::string add;
  int added = 0;
  for (size_t i = 0; i < utf8.size();) {
    unsigned char c = utf8[i];
    size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
    if (maxLength > 0 && count >= maxLength) break;
    if (c == '\r' || (c == '\n' && !multiline)) { i += len; continue; } // one line, or \n only
    add.append(utf8, i, len);
    i += len;
    count++;
    added++;
  }
  if (add.empty() && lo == hi) return;
  const size_t b0 = byteOf(ed.text, lo), b1 = byteOf(ed.text, hi);
  ed.text.replace(b0, b1 - b0, add);
  ed.goalX = -1;
  ed.anchor = ed.caret = lo + added; // before the change event, which reads it
  emitChange(editing_);
  setSelection(editing_, lo + added, lo + added);
}

// Caret stops from the field's last layout (cluster boundaries), up to n; every code point if it
// hasn't been painted yet.
static std::vector<int> stopsFor(const TextLayoutResult& layout, bool laidOut, int n) {
  std::vector<int> stops;
  if (laidOut) {
    for (int s : caretStops(layout))
      if (s <= n) stops.push_back(s);
  }
  if (stops.empty() || stops.back() != n) {
    stops.clear();
    for (int i = 0; i <= n; ++i) stops.push_back(i);
  }
  return stops;
}

void GLMountingManager::backspace() {
  if (webEditing_ >= 0) { webviews_.editKey(webEditing_, "Backspace"); return; }
  if (editing_ < 0) return;
  auto& ed = editors_[editing_];
  if (ed.anchor == ed.caret) {
    if (ed.caret == 0) return;
    ed.anchor = ed.caret - 1; // one code point, as phones do (a cluster's marks one by one)
  }
  replaceSelection({});
}

void GLMountingManager::deleteForward() {
  if (webEditing_ >= 0) { webviews_.editKey(webEditing_, "Delete"); return; }
  if (editing_ < 0) return;
  auto& ed = editors_[editing_];
  if (ed.anchor == ed.caret) {
    const int n = cpCount(ed.text);
    if (ed.caret >= n) return;
    refreshEditorLayout(editing_, ed);
    int next = n;
    for (int st : stopsFor(ed.layout, ed.laidOut, n))
      if (st > ed.caret) { next = st; break; }
    ed.anchor = next; // a whole cluster
  }
  replaceSelection({});
}

void GLMountingManager::moveCaret(CaretMove move, bool extend) {
  if (webEditing_ >= 0) {
    const char* key = move == CaretMove::Left ? "ArrowLeft" : move == CaretMove::Right ? "ArrowRight"
                    : move == CaretMove::Home ? "Home" : move == CaretMove::End ? "End" : nullptr;
    if (key) webviews_.editKey(webEditing_, key);
    return;
  }
  if (editing_ < 0) return;
  auto& ed = editors_[editing_];
  const HostView* v = findView(editing_);
  const bool multiline = v && v->view.props && static_cast<const WebOSTextInputProps&>(*v->view.props).multiline;
  const int n = cpCount(ed.text);
  if (move == CaretMove::All) { ed.goalX = -1; setSelection(editing_, 0, n); return; }
  refreshEditorLayout(editing_, ed);
  const auto stops = stopsFor(ed.layout, ed.laidOut, n);
  const bool laidOut = ed.laidOut && !ed.layout.lines.empty();
  const CaretPosition at = laidOut ? caretPosition(ed.layout, ed.caret) : CaretPosition{};
  const TextLine* line = laidOut ? &ed.layout.lines[at.line] : nullptr;
  const int lo = std::min(ed.anchor, ed.caret), hi = std::max(ed.anchor, ed.caret);
  int to = ed.caret;
  float goal = -1;
  switch (move) {
    case CaretMove::Left:
    case CaretMove::Right: {
      // the arrow's direction on screen: backwards in a right-to-left line
      const bool forward = (move == CaretMove::Right) != (line && line->rtl);
      if (!extend && lo != hi) { to = forward ? hi : lo; break; } // collapse the selection
      if (forward) {
        to = n;
        for (int st : stops) if (st > ed.caret) { to = st; break; }
      } else {
        to = 0;
        for (int st : stops) if (st < ed.caret) to = st;
      }
      break;
    }
    case CaretMove::Home:
    case CaretMove::End:
      if (!line) { to = move == CaretMove::Home ? 0 : n; break; }
      if (move == CaretMove::Home) to = line->sourceStart;
      else if (line->breakIndex >= 0) to = line->breakIndex;              // before the newline
      else if (at.line + 1 < int(ed.layout.lines.size())) {               // a wrapped line: before its end
        to = line->sourceStart;
        for (int st : stops) if (st < line->sourceEnd) to = std::max(to, st);
      } else to = n;
      break;
    case CaretMove::Up:
    case CaretMove::Down: {
      if (!multiline || !line) return; // one line: nothing above or below
      auto dxOf = [&](int l) { return l < int(ed.lineDx.size()) ? ed.lineDx[l] : 0.0f; };
      goal = ed.goalX >= 0 ? ed.goalX : at.x + dxOf(at.line); // on screen, so alignment is kept
      const int target = at.line + (move == CaretMove::Up ? -1 : 1);
      if (target < 0) to = 0;
      else if (target >= int(ed.layout.lines.size())) to = n;
      else to = std::min(n, caretFromX(ed.layout, target, goal - dxOf(target)));
      break;
    }
    case CaretMove::All: break;
  }
  setSelection(editing_, extend ? ed.anchor : to, to);
  ed.goalX = goal;
}

bool GLMountingManager::placeCaretAt(Point p) {
  if (editing_ < 0) return false;
  auto& ed = editors_[editing_];
  if (!ed.laidOut || ed.layout.lines.empty()) return false;
  refreshEditorLayout(editing_, ed);
  if (p.x < ed.boxX || p.y < ed.boxY || p.x >= ed.boxX + ed.boxW || p.y >= ed.boxY + ed.boxH) return false;
  const auto& lines = ed.layout.lines;
  const float y = p.y - ed.originY;
  int l = 0;
  while (l + 1 < int(lines.size()) && y >= lines[l].top + lines[l].height) ++l;
  const float dx = l < int(ed.lineDx.size()) ? ed.lineDx[l] : 0;
  const int at = std::min(cpCount(ed.text), caretFromX(ed.layout, l, p.x - ed.originX - dx));
  ed.goalX = -1;
  setSelection(editing_, at, at);
  return true;
}

void GLMountingManager::enter() {
  if (webEditing_ >= 0) { // the page's Enter (a form submits); the keyboard closes
    webviews_.editKey(webEditing_, "Enter");
    endEditing(true);
    return;
  }
  if (editing_ < 0) return;
  const HostView* v = findView(editing_);
  const auto* props = v && v->view.props ? &static_cast<const WebOSTextInputProps&>(*v->view.props) : nullptr;
  const std::string behavior = props ? props->submitBehavior : std::string();
  if (behavior == "newline" || (behavior.empty() && props && props->multiline)) {
    insertText("\n");
  } else if (behavior == "submit") { // the keyboard stays up
    if (v && v->view.eventEmitter) {
      const auto& ed = editors_[editing_];
      std::static_pointer_cast<const WebOSTextInputEventEmitter>(v->view.eventEmitter)->onSubmitEditing(ed.text, ed.eventCount);
    }
  } else {
    endEditing(true);
  }
}

void GLMountingManager::endEditing(bool submit) {
  if (webEditing_ >= 0) {
    webEditing_ = -1;
    editorDirty_ = true;
    if (keyboard_) keyboard_(false);
    return;
  }
  if (editing_ < 0) return;
  Tag tag = editing_;
  editing_ = -1;
  editorDirty_ = true;
  if (keyboard_) keyboard_(false);
  const HostView* v = findView(tag);
  if (v && v->view.eventEmitter) {
    auto em = std::static_pointer_cast<const WebOSTextInputEventEmitter>(v->view.eventEmitter);
    const auto& ed = editors_[tag];
    if (submit) em->onSubmitEditing(ed.text, ed.eventCount);
    em->onEndEditing(ed.text, ed.eventCount);
  }
}

// A TextInput line's width without the caret sentinel, and its x offset for the alignment.
static float editorLineWidth(const TextLine& line, int sentinel) {
  float w = line.width;
  for (const auto& g : line.glyphs)
    if (g.fragment == sentinel) w -= g.advance;
  return std::max(0.0f, w);
}
static float editorLineDx(const TextLine& line, float w, TextAlignment align, float cw) {
  if (align == TextAlignment::Center) return (cw - w) / 2;
  if (alignsRight(align, line.rtl)) return cw - w;
  return 0.0f;
}

void GLMountingManager::refreshEditorLayout(Tag tag, Editor& ed) {
  if (!ed.laidOut || ed.laidText == ed.text) return;
  const HostView* v = findView(tag);
  if (!v || !v->view.props) return;
  const auto& props = static_cast<const WebOSTextInputProps&>(*v->view.props);
  ParagraphAttributes para;
  para.maximumNumberOfLines = props.multiline ? 0 : 1;
  const float wrap = props.multiline ? ed.contentW : std::numeric_limits<float>::infinity();
  AttributedString body = webosTextInputCaretString(props, ed.text);
  const int sentinel = int(body.getFragments().size()) - 1;
  ed.layout = layoutParagraph(body, para, wrap, ed.scale);
  const TextAlignment align = props.textAttributes.alignment.value_or(TextAlignment::Natural);
  ed.lineDx.clear();
  for (const auto& line : ed.layout.lines)
    ed.lineDx.push_back(editorLineDx(line, editorLineWidth(line, sentinel), align, ed.contentW));
  ed.laidText = ed.text;
}

void GLMountingManager::paintTextInput(const ShadowView& sv, const Mat4& model, float opacity, float scale) {
  const auto& props = static_cast<const WebOSTextInputProps&>(*sv.props);
  auto it = editors_.find(sv.tag);
  const std::string& text = it != editors_.end() ? it->second.text : props.text;
  const auto& lm = sv.layoutMetrics;
  const auto& in = lm.contentInsets;
  float cw = lm.frame.size.width - in.left - in.right, ch = lm.frame.size.height - in.top - in.bottom;
  const bool multiline = props.multiline, editing = editing_ == sv.tag;
  ParagraphAttributes para;
  para.maximumNumberOfLines = multiline ? 0 : 1;
  const float wrap = multiline ? cw : std::numeric_limits<float>::infinity();
  TextAlignment align = props.textAttributes.alignment.value_or(TextAlignment::Natural);

  // While editing, the text is laid out with the caret sentinel after it (its last fragment), and
  // painted from that layout without the sentinel; an empty field shows its placeholder as well.
  AttributedString body = editing ? webosTextInputCaretString(props, text) : webosTextInputDisplayString(props, text, false);
  const int sentinel = editing ? int(body.getFragments().size()) - 1 : -1;
  auto layout = layoutParagraph(body, para, wrap, scale);
  std::optional<AttributedString> placeholder;
  std::optional<TextLayoutResult> placeholderLayout;
  if (editing && text.empty() && !props.placeholder.empty()) {
    placeholder = webosTextInputDisplayString(props, text, false);
    placeholderLayout = layoutParagraph(*placeholder, para, wrap, scale);
  }

  // the caret (the selection's moving end); at the end of the text it is where the sentinel landed
  const TextLine* caretLine = nullptr;
  float caretX = 0;
  int selLo = 0, selHi = 0;
  if (editing && it != editors_.end() && !layout.lines.empty()) {
    const int n = cpCount(text);
    const auto& ed = it->second;
    selLo = std::clamp(std::min(ed.anchor, ed.caret), 0, n);
    selHi = std::clamp(std::max(ed.anchor, ed.caret), 0, n);
    CaretPosition cp = caretPosition(layout, std::clamp(ed.caret, 0, n));
    caretLine = &layout.lines[cp.line];
    caretX = cp.x;
  }
  auto lineWidth = [&](const TextLine& line) { return editorLineWidth(line, sentinel); };
  auto lineDx = [&](const TextLine& line, float w) { return editorLineDx(line, w, align, cw); };

  // offsets: single line, vertically centred and scrolled left to keep the caret in view; multiline,
  // from the top and scrolled up to keep the caret's line in view
  float sx = 0, dy = 0;
  if (!multiline) {
    dy = (ch - layout.height) / 2;
    if (caretLine) {
      float cx = lineDx(*caretLine, lineWidth(*caretLine)) + caretX;
      if (cx > cw - 2) sx = cw - 2 - cx;
      else if (cx < 0) sx = -cx;
    }
  } else if (caretLine && caretLine->top + caretLine->height > ch) {
    dy = ch - (caretLine->top + caretLine->height);
  }

  if (editing) {
    // keep what is being typed above the keyboard panel: the field, or in a field taller than the
    // room above the panel, the caret's line
    constexpr float kPanelTop = 620, kMargin = 24;
    float top = model[13] / scale + pan_; // unpanned, points
    float bottom = top + lm.frame.size.height;
    if (multiline && caretLine) bottom = std::min(bottom, top + in.top + dy + caretLine->top + caretLine->height + in.bottom);
    float want = std::max(0.0f, std::min(bottom + kMargin - kPanelTop, top - kMargin)); // never above the screen
    if (want != panTarget_) { panTarget_ = want; editorDirty_ = true; }
  }

  pushClip(model[12] + in.left * scale, model[13] + in.top * scale, cw * scale, ch * scale);
  auto attrs = TextAttributes::defaultTextAttributes();
  attrs.apply(props.textAttributes);
  const SharedColor caretColor = props.selectionColor ? props.selectionColor
      : (attrs.foregroundColor ? attrs.foregroundColor : colorFromRGBA(0, 0, 0, 255));
  if (editing && selHi > selLo) { // the selection, under the text: selectionColor (else the caret's) at 40%
    BoxStyle hl;
    hl.fill = toRGBA(caretColor);
    hl.opacity = opacity * 0.4f;
    for (int l = 0; l < int(layout.lines.size()); ++l) {
      const auto& line = layout.lines[l];
      float lx = in.left + sx + lineDx(line, lineWidth(line));
      for (auto [x0, x1] : selectionSpans(layout, l, selLo, selHi)) {
        hl.width = (x1 - x0) * scale;
        hl.height = line.height * scale;
        painter_.drawBox(mat4Mul(model, mat4Translate((lx + x0) * scale, (in.top + dy + line.top) * scale)), hl);
      }
    }
  }
  std::vector<GLPainter::GlyphQuad> quads;
  TextShadows shadows;
  auto addGlyphs = [&](const TextLayoutResult& l, const AttributedString& s, int skip) {
    const auto& frags = s.getFragments();
    for (const auto& line : l.lines) {
      float dx = sx + lineDx(line, skip >= 0 ? lineWidth(line) : line.width);
      for (const auto& g : line.glyphs) {
        if (g.fragment == skip) continue;
        const auto& a = frags[g.fragment].textAttributes;
        RGBA c = a.foregroundColor ? toRGBA(a.foregroundColor) : RGBA{0, 0, 0, 1};
        quads.push_back({g.face, g.glyph, g.pixelSize, (in.left + dx + g.x + g.dx) * scale,
                         (in.top + dy + line.baseline - g.dy) * scale, c});
        shadows.add(a, quads.back(), scale);
      }
    }
  };
  if (placeholderLayout) addGlyphs(*placeholderLayout, *placeholder, -1);
  addGlyphs(layout, body, sentinel);
  shadows.draw(painter_, model, opacity, scale);
  painter_.drawGlyphs(model, quads, opacity);
  if (editing && caretOn_ && caretLine && selHi == selLo) {
    float h = caretLine->height;
    BoxStyle caret;
    caret.width = std::max(2.0f, scale * 2);
    caret.height = h * 0.8f * scale;
    caret.fill = toRGBA(caretColor);
    caret.opacity = opacity;
    float cx = in.left + sx + lineDx(*caretLine, lineWidth(*caretLine)) + caretX;
    float cy = in.top + dy + caretLine->top + h * 0.1f;
    painter_.drawBox(mat4Mul(model, mat4Translate(cx * scale, cy * scale)), caret);
  }
  popClip();
  if (editing && it != editors_.end()) { // for caret moves and pointer hits
    auto& ed = it->second;
    ed.layout = layout;
    ed.lineDx.clear();
    for (const auto& line : layout.lines) ed.lineDx.push_back(lineDx(line, lineWidth(line)));
    ed.originX = model[12] / scale + in.left + sx;
    ed.originY = model[13] / scale + pan_ + in.top + dy;
    ed.boxX = model[12] / scale;
    ed.boxY = model[13] / scale + pan_;
    ed.boxW = lm.frame.size.width;
    ed.boxH = lm.frame.size.height;
    ed.laidOut = true;
    ed.laidText = text;
    ed.contentW = cw;
    ed.scale = scale;
  }
}

} // namespace rnwebos

namespace rnwebos {

// One exported video window per mounted WebOSVideoSurface; JS learns its id via onVideoWindow.
void GLMountingManager::syncVideos() {
  std::unordered_map<Tag, const HostView*> seen;
  std::function<void(const ViewTree&, const HostView&)> walk = [&](const ViewTree& tree, const HostView& n) {
    if (n.view.componentName && std::strcmp(n.view.componentName, "WebOSVideoSurface") == 0) seen[n.view.tag] = &n;
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root);
  for (auto it = videos_.begin(); it != videos_.end();) {
    if (seen.count(it->first)) { ++it; continue; }
    VideoPlane::releaseWindow(it->second.windowId);
    it = videos_.erase(it);
  }
  for (auto& [tag, view] : seen) {
    if (videos_.count(tag)) continue;
    auto& v = videos_[tag];
    v.windowId = VideoPlane::createWindow();
    if (view->view.eventEmitter)
      std::static_pointer_cast<const WebOSVideoSurfaceEventEmitter>(view->view.eventEmitter)->onVideoWindow(v.windowId);
  }
}

} // namespace rnwebos

namespace rnwebos {

// lottie-react-native's views: their props to the renderer after each mount
void GLMountingManager::syncLotties() {
  std::vector<LottieRenderer::Mounted> mounted;
  std::function<void(const ViewTree&, const HostView&)> walk = [&](const ViewTree& tree, const HostView& n) {
    if (n.view.componentName && std::strcmp(n.view.componentName, "LottieAnimationView") == 0 && n.view.props)
      mounted.push_back({n.view.tag, static_cast<const LottieAnimationViewProps*>(n.view.props.get()),
                         std::static_pointer_cast<const LottieAnimationViewEventEmitter>(n.view.eventEmitter)});
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root);
  lottie_.sync(mounted);
}

void GLMountingManager::paintLottie(const ShadowView& sv, const Mat4& model, const float radii[4], float opacity,
                                    float scale) {
  const float bw = sv.layoutMetrics.frame.size.width * scale, bh = sv.layoutMetrics.frame.size.height * scale;
  // in pixels on screen, with the view's own scale transforms (as images are decoded)
  float zoom = std::sqrt(model[0] * model[0] + model[1] * model[1]);
  int pw = int(std::lround(bw * std::max(zoom, 0.01f))), ph = int(std::lround(bh * std::max(zoom, 0.01f)));
  if (const auto* f = lottie_.frame(sv.tag, pw, ph)) {
    float dest[4] = {0, 0, bw, bh};
    painter_.drawImage(model, bw, bh, radii, f->texture, dest, opacity, f->version);
  }
}

// react-native-svg (compat/react-native-svg.js): the <svg> views mounted, for the renderer to
// drop the textures of the others
void GLMountingManager::syncSvgs() {
  std::unordered_set<Tag> mounted;
  std::function<void(const ViewTree&, const HostView&)> walk = [&](const ViewTree& tree, const HostView& n) {
    if (n.view.componentName && std::strcmp(n.view.componentName, "WebOSSvgView") == 0) mounted.insert(n.view.tag);
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root);
  svg_.retain(mounted);
}

namespace {
// The elements under an <svg> view, as SVG text: each WebOSSvgNode is <tag attrs>text children</tag>;
// any other view in between (a component's wrapper) only passes its children through, but a
// focusable one (react-native-svg's onPress: a Pressable around the element) groups them in
// <g id="rnw<tag>">, so its shape can be found in the drawing (`pressable` gets its tag).
std::string svgAttr(const std::string& tag, const char* name, bool* found);
void appendSvgChildren(const ViewTree& tree, const HostView& n, std::string& out, std::vector<Tag>& pressable);

const WebOSSvgNodeProps* svgNodeProps(const HostView& v) {
  if (!v.view.componentName || std::strcmp(v.view.componentName, "WebOSSvgNode") != 0 || !v.view.props) return nullptr;
  return static_cast<const WebOSSvgNodeProps*>(v.view.props.get());
}

// the first element under `n` whose tag is `tag` (and, with an id, whose id it is)
const HostView* findSvgNode(const ViewTree& tree, const HostView& n, const std::string& tag, const std::string& id = {}) {
  for (Tag c : n.children) {
    const HostView* ch = tree.find(c);
    if (!ch) continue;
    if (const auto* p = svgNodeProps(*ch); p && p->svgTag == tag && (id.empty() || svgAttr(" " + p->svgAttrs, "id", nullptr) == id))
      return ch;
    if (const HostView* deeper = findSvgNode(tree, *ch, tag, id)) return deeper;
  }
  return nullptr;
}

// the text runs under `n` (TSpans' too), unescaped
void svgPlainText(const ViewTree& tree, const HostView& n, std::string& out) {
  for (Tag c : n.children) {
    const HostView* ch = tree.find(c);
    if (!ch) continue;
    if (const auto* p = svgNodeProps(*ch)) {
      std::string t = p->svgText;
      for (auto [from, to] : {std::pair{"&lt;", "<"}, {"&quot;", "\""}, {"&amp;", "&"}})
        for (size_t at; (at = t.find(from)) != std::string::npos;) t.replace(at, std::strlen(from), to);
      out += t;
    }
    svgPlainText(tree, *ch, out);
  }
}

// an attribute list without `name`
std::string withoutSvgAttr(std::string attrs, const char* name) {
  attrs = " " + attrs;
  const std::string key = std::string(" ") + name + "=";
  size_t at = attrs.find(key);
  if (at == std::string::npos) return attrs.substr(1);
  size_t q = at + key.size();
  size_t e = q < attrs.size() ? attrs.find(attrs[q], q + 1) : std::string::npos;
  if (e != std::string::npos) attrs.erase(at, e + 1 - at);
  return attrs.substr(1);
}

const HostView* g_svgRoot = nullptr; // the <svg> view being written (TextPath's href is found in it)

// <text> with a <textPath>: its characters laid on the referenced path (SvgTextPath.h), in a
// group with the text's transform
bool appendTextOnPath(const ViewTree& tree, const HostView& text, const WebOSSvgNodeProps& p, std::string& out) {
  const HostView* tp = findSvgNode(tree, text, "textPath");
  if (!tp || !g_svgRoot) return false;
  const auto& tpp = *svgNodeProps(*tp);
  const std::string attrs = " " + p.svgAttrs, tpAttrs = " " + tpp.svgAttrs;
  std::string href = svgAttr(tpAttrs, "xlink:href", nullptr);
  if (href.empty()) href = svgAttr(tpAttrs, "href", nullptr);
  if (!href.empty() && href[0] == '#') href.erase(0, 1);
  const HostView* path = href.empty() ? nullptr : findSvgNode(tree, *g_svgRoot, "path", href);
  if (!path) return true; // nothing to lay it on: not drawn
  TextOnPath t;
  svgPlainText(tree, *tp, t.text);
  std::string each = p.svgAttrs;
  for (const char* name : {"x", "y", "dx", "dy", "text-anchor", "transform", "rotate"}) each = withoutSvgAttr(each, name);
  t.attrs = each;
  bool has = false;
  std::string size = svgAttr(attrs, "font-size", &has);
  if (has) t.fontSize = std::strtof(size.c_str(), nullptr);
  else t.attrs += " font-size=\"12\""; // react-native-svg's default, said to ThorVG too
  t.fontFamily = svgAttr(attrs, "font-family", nullptr);
  t.fontWeight = svgAttr(attrs, "font-weight", nullptr);
  t.fontStyle = svgAttr(attrs, "font-style", nullptr);
  t.startOffset = svgAttr(tpAttrs, "startOffset", nullptr);
  t.anchor = svgAttr(attrs, "text-anchor", nullptr);
  const std::string transform = svgAttr(attrs, "transform", nullptr);
  out += transform.empty() ? "<g>" : "<g transform=\"" + transform + "\">";
  out += layTextOnPath(t, svgAttr(" " + svgNodeProps(*path)->svgAttrs, "d", nullptr));
  out += "</g>";
  return true;
}

void appendSvgChildren(const ViewTree& tree, const HostView& n, std::string& out, std::vector<Tag>& pressable) {
  for (Tag c : n.children) {
    const HostView* ch = tree.find(c);
    if (!ch) continue;
    if (!ch->view.componentName || std::strcmp(ch->view.componentName, "WebOSSvgNode") != 0 || !ch->view.props) {
      const bool press = ch->view.props && static_cast<const ViewProps&>(*ch->view.props).focusable;
      if (press) {
        out += "<g id=\"rnw" + std::to_string(ch->view.tag) + "\">";
        pressable.push_back(ch->view.tag);
      }
      appendSvgChildren(tree, *ch, out, pressable);
      if (press) out += "</g>";
      continue;
    }
    const auto& p = static_cast<const WebOSSvgNodeProps&>(*ch->view.props);
    if (p.svgTag == "text" && appendTextOnPath(tree, *ch, p, out)) continue;
    if (p.svgTag.empty()) { // a run of text (in <text>), or a wrapper
      out += p.svgText;
      appendSvgChildren(tree, *ch, out, pressable);
      continue;
    }
    out += '<';
    out += p.svgTag;
    if (!p.svgAttrs.empty()) out += ' ' + p.svgAttrs;
    out += '>';
    out += p.svgText;
    appendSvgChildren(tree, *ch, out, pressable);
    out += "</" + p.svgTag + '>';
  }
}

// The value of attribute `name` in an element's start tag, or "" (and whether it was there)
std::string svgAttr(const std::string& tag, const char* name, bool* found) {
  std::string key = std::string(" ") + name + "=";
  size_t at = 0;
  while ((at = tag.find(key, at)) != std::string::npos) {
    size_t q = at + key.size();
    if (q < tag.size() && (tag[q] == '"' || tag[q] == '\'')) {
      size_t e = tag.find(tag[q], q + 1);
      if (e == std::string::npos) break;
      if (found) *found = true;
      return tag.substr(q + 1, e - q - 1);
    }
    at = q;
  }
  if (found) *found = false;
  return {};
}

// A whole document (SvgXml) at the view's size: its root's width/height become the view's, with a
// viewBox from the old ones when it has none, so preserveAspectRatio fits it as browsers do.
std::string sizedSvgDocument(const std::string& xml, float w, float h) {
  size_t start = xml.find("<svg");
  if (start == std::string::npos) return xml;
  size_t end = xml.find('>', start);
  if (end == std::string::npos) return xml;
  std::string tag = xml.substr(start, end - start);
  for (char& ch : tag)
    if (ch == '\n' || ch == '\t' || ch == '\r') ch = ' ';
  bool hasViewBox = false, hasW = false, hasH = false;
  svgAttr(tag, "viewBox", &hasViewBox);
  std::string ow = svgAttr(tag, "width", &hasW), oh = svgAttr(tag, "height", &hasH);
  // drop width= and height=
  for (const char* name : {"width", "height"}) {
    std::string key = std::string(" ") + name + "=";
    size_t at = tag.find(key);
    if (at == std::string::npos) continue;
    size_t q = at + key.size();
    size_t e = q < tag.size() ? tag.find(tag[q], q + 1) : std::string::npos;
    if (e != std::string::npos) tag.erase(at, e + 1 - at);
  }
  char buf[160];
  std::snprintf(buf, sizeof buf, " width=\"%g\" height=\"%g\"", double(w), double(h));
  tag += buf;
  if (!hasViewBox && hasW && hasH) {
    float vw = std::strtof(ow.c_str(), nullptr), vh = std::strtof(oh.c_str(), nullptr);
    if (vw > 0 && vh > 0) {
      std::snprintf(buf, sizeof buf, " viewBox=\"0 0 %g %g\"", double(vw), double(vh));
      tag += buf;
    }
  }
  return xml.substr(0, start) + tag + xml.substr(end);
}
} // namespace

void GLMountingManager::paintSvg(const ViewTree& tree, const HostView& node, const Mat4& model, const float radii[4],
                                 float opacity, float scale) {
  const ShadowView& sv = node.view;
  const float w = sv.layoutMetrics.frame.size.width, h = sv.layoutMetrics.frame.size.height;
  if (w <= 0 || h <= 0 || !sv.props) return;
  const auto& p = static_cast<const WebOSSvgViewProps&>(*sv.props);
  std::string doc;
  std::vector<Tag> pressable;
  if (!p.xml.empty()) {
    doc = sizedSvgDocument(p.xml, w, h);
  } else {
    char head[200];
    std::snprintf(head, sizeof head,
                  "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" width=\"%g\" height=\"%g\"",
                  double(w), double(h));
    doc = head;
    if (p.svgAttrs.find("viewBox=") == std::string::npos) {
      std::snprintf(head, sizeof head, " viewBox=\"0 0 %g %g\"", double(w), double(h));
      doc += head;
    }
    if (!p.svgAttrs.empty()) doc += ' ' + p.svgAttrs;
    doc += '>';
    g_svgRoot = &node;
    appendSvgChildren(tree, node, doc, pressable);
    g_svgRoot = nullptr;
    doc += "</svg>";
  }
  const float bw = w * scale, bh = h * scale;
  float zoom = std::sqrt(model[0] * model[0] + model[1] * model[1]);
  int pw = int(std::lround(bw * std::max(zoom, 0.01f))), ph = int(std::lround(bh * std::max(zoom, 0.01f)));
  const auto* f = svg_.frame(sv.tag, doc, pw, ph, pressable);
  if (svg_.takeShapesChanged()) svgShapesChanged_ = true; // focus looks again (drainPending)
  if (f) {
    float dest[4] = {0, 0, bw, bh};
    painter_.drawImage(model, bw, bh, radii, f->texture, dest, opacity, f->version);
  }
}

} // namespace rnwebos

namespace rnwebos {

// <WebView>s: their props and size to the renderer after each mount
void GLMountingManager::syncWebViews() {
  std::vector<WebViewRenderer::Mounted> mounted;
  std::function<void(const ViewTree&, const HostView&)> walk = [&](const ViewTree& tree, const HostView& n) {
    if (n.view.componentName && std::strcmp(n.view.componentName, "WebOSWebView") == 0 && n.view.props)
      mounted.push_back({n.view.tag, static_cast<const WebOSWebViewProps*>(n.view.props.get()),
                         std::static_pointer_cast<const WebOSWebViewEventEmitter>(n.view.eventEmitter),
                         n.view.layoutMetrics.frame.size.width, n.view.layoutMetrics.frame.size.height});
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root);
  webviews_.sync(mounted);
}

bool GLMountingManager::webArrow(int direction) {
  const Tag t = focus_.focused();
  if (t < 0 || !webviews_.has(t)) return false;
  return webviews_.arrow(t, direction);
}

void GLMountingManager::webEntered(int direction) {
  const Tag t = focus_.focused();
  if (t >= 0 && webviews_.has(t)) webviews_.enter(t, direction);
}

bool GLMountingManager::webActivate() {
  const Tag t = focus_.focused();
  if (t < 0 || !webviews_.has(t)) return false;
  if (webviews_.activate(t) == 2) { // a text field: the keyboard comes up, typing goes to the page
    if (editing_ >= 0) endEditing(false);
    webEditing_ = t;
    editorDirty_ = true;
    if (keyboard_) keyboard_(true);
  }
  return true; // OK on a WebView is the page's, focused element or not
}

bool GLMountingManager::webPointer(Point p, int kind, float dy) {
  Tag found = -1;
  Point at{};
  std::function<void(const ViewTree&, const HostView&, Point)> walk = [&](const ViewTree& tree, const HostView& n, Point o) {
    const auto& f = n.view.layoutMetrics.frame;
    const Point abs{o.x + f.origin.x, o.y + f.origin.y};
    if (n.view.componentName && std::strcmp(n.view.componentName, "WebOSWebView") == 0 && webviews_.has(n.view.tag) &&
        p.x >= abs.x && p.y >= abs.y && p.x < abs.x + f.size.width && p.y < abs.y + f.size.height) {
      found = n.view.tag; // the last one painted, the topmost
      at = abs;
    }
    Point child = abs;
    if (auto it = scrollers_.find(n.view.tag); it != scrollers_.end()) {
      child.x -= it->second.offset.x;
      child.y -= it->second.offset.y;
    }
    for (Tag c : n.children)
      if (const HostView* ch = tree.find(c)) walk(tree, *ch, child);
  };
  for (auto& [sid, tree] : trees_)
    if (const HostView* root = tree->find(tree->rootTag())) walk(*tree, *root, {0, 0});
  if (found < 0) return false;
  const float x = float(p.x - at.x), y = float(p.y - at.y);
  if (kind == 0) {
    focus_.requestFocus(found);
    webviews_.click(found, x, y);
  } else if (kind == 1) {
    webviews_.scroll(found, 0, dy);
  } else {
    webviews_.hover(found, x, y);
  }
  return true;
}

} // namespace rnwebos
