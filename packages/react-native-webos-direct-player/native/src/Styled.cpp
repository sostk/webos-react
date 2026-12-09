// SPDX-License-Identifier: MIT
#include "Styled.h"

#include <dirent.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

extern "C" int direct_font_family(const char* path, char* out, unsigned size);

namespace direct {
namespace {

constexpr size_t kFonts = 48 << 20; // at most, of a video's own
constexpr size_t kBoxes = 8;
constexpr size_t kOldFiles = 12;
constexpr const char* kFontFolder = "/usr/share/fonts/";

std::string firstOf(std::initializer_list<const char*> names) {
  for (const char* n : names)
    if (FILE* f = std::fopen((std::string(kFontFolder) + n).c_str(), "rb")) {
      std::fclose(f);
      return std::string(kFontFolder) + n;
    }
  return {};
}

} // namespace

Styled::~Styled() {
  {
    std::lock_guard lock(wantedMutex_);
    quit_ = true;
    wanted_.notify_all();
  }
  if (thread_.joinable()) thread_.join();
  for (auto& d : drawn_) removePicture(d.picture.uri);
  for (auto& uri : old_) removePicture(uri);
  for (auto& [stream, t] : tracks_) ass_free_track(t);
  if (renderer_) ass_renderer_done(renderer_);
  if (library_) ass_library_done(library_);
}

bool Styled::library() {
  if (library_ || !(library_ = ass_library_init())) return library_;
  ass_set_message_cb(library_, [](int level, const char* format, va_list args, void*) {
    if (level > 2) return; // warnings and what is worse: 0 fatal, 1 error, 2 warning
    char line[300];
    std::vsnprintf(line, sizeof line, format, args);
    std::printf("[direct] libass: %s\n", line);
  }, nullptr);
  ass_set_extract_fonts(library_, 1);
  return true;
}

bool Styled::renderer() {
  if (renderer_ || !library()) return renderer_;
  // The TV's fonts: one for a style's font that isn't there, one for letters that one hasn't
  std::string family = "sans-serif";
  for (const std::string& path : {firstOf({"LG_Smart_UI-Regular.ttf", "LG_Display-Regular.ttf", "DroidSans.ttf"}), firstOf({"LG_Smart_UI-Bold.ttf", "LG_Display-Bold.ttf", "DroidSans-Bold.ttf"})}) {
    FILE* f = path.empty() ? nullptr : std::fopen(path.c_str(), "rb");
    if (!f) continue;
    std::vector<char> data;
    char block[65536];
    for (size_t n; (n = std::fread(block, 1, sizeof block, f)) > 0;) data.insert(data.end(), block, block + n);
    std::fclose(f);
    char name[128];
    if (family == "sans-serif" && direct_font_family(path.c_str(), name, sizeof name)) family = name;
    ass_add_font(library_, path.c_str(), data.data(), int(data.size()));
  }
  const std::string other = firstOf({"DroidSansFallback.ttf", "NotoSansCJK-Regular.ttc", "LG_Smart_UI-Regular.ttf", "LG_Display-Regular.ttf", "DroidSans.ttf"});
  std::printf("[direct] subtitle fonts: %s, then %s\n", family.c_str(), other.c_str());
  if (!(renderer_ = ass_renderer_init(library_))) return false;
  ass_set_fonts(renderer_, other.empty() ? nullptr : other.c_str(), family.c_str(), ASS_FONTPROVIDER_NONE, nullptr, 0);
  ass_set_cache_limits(renderer_, 2000, 24); // glyphs, MB of bitmaps
  ass_set_frame_size(renderer_, canvasWidth_, canvasHeight_);
  if (width_ > 0) ass_set_storage_size(renderer_, width_, height_);
  return true;
}

bool Styled::open(int stream, const AVCodecParameters* p) {
  std::lock_guard lock(mutex_);
  if (!knows(p->codec_id) || !p->extradata_size || !library()) return false;
  ASS_Track* t = ass_new_track(library_);
  if (!t) return false;
  ass_process_codec_private(t, reinterpret_cast<const char*>(p->extradata), p->extradata_size);
  tracks_[stream] = t;
  return true;
}

void Styled::addFont(const std::string& name, const AVCodecParameters* p) {
  std::lock_guard lock(mutex_);
  if (p->extradata_size <= 0 || fontBytes_ + size_t(p->extradata_size) > kFonts || !library()) return;
  fontBytes_ += size_t(p->extradata_size);
  ass_add_font(library_, name.c_str(), reinterpret_cast<const char*>(p->extradata), p->extradata_size);
}

// The canvas is the picture's shape, as large as the screen takes it
void Styled::setVideo(int width, int height) {
  std::lock_guard lock(mutex_);
  if (width <= 0 || height <= 0) return;
  width_ = width;
  height_ = height;
  const double scale = std::min(1920. / width, 1080. / height);
  canvasWidth_ = std::max(16, int(width * scale + .5));
  canvasHeight_ = std::max(16, int(height * scale + .5));
  if (!renderer_) return;
  ass_set_frame_size(renderer_, canvasWidth_, canvasHeight_);
  ass_set_storage_size(renderer_, width_, height_);
}

bool Styled::has(int stream) const {
  std::lock_guard lock(mutex_);
  return tracks_.count(stream);
}

void Styled::add(const AVPacket* p, int64_t time, int64_t duration) {
  if (time == kNone) return;
  {
    std::lock_guard lock(mutex_);
    auto it = tracks_.find(p->stream_index);
    if (it == tracks_.end()) return;
    // (libass passes over one it has, by its number: read again after a seek back)
    std::string line(reinterpret_cast<const char*>(p->data), size_t(p->size));
    ass_process_chunk(it->second, line.c_str(), int(line.size()), time / 1000, (duration > 0 ? duration : 4000000) / 1000);
  }
  std::lock_guard lock(wantedMutex_);
  dirty_ = true;
}

void Styled::select(int stream) {
  const bool known = has(stream); // (not with wantedMutex_: the thread takes them the other way round)
  std::lock_guard lock(wantedMutex_);
  if (stream == selected_) return;
  selected_ = stream;
  screen_ = {};
  time_ = last_ = kNone;
  dirty_ = true;
  if (known && !thread_.joinable()) thread_ = std::thread([this] { thread(); });
  wanted_.notify_all();
}

Screen Styled::at(int64_t now) {
  std::lock_guard lock(wantedMutex_);
  if (selected_ < 0) return {};
  const int64_t next = now == last_ ? now : now + kAhead; // (it may be paused)
  last_ = now;
  if (next != time_ || dirty_) {
    time_ = next;
    wanted_.notify_all();
  }
  return screen_;
}

void Styled::thread() {
  int shown = -1;
  int64_t done = kNone;
  for (;;) {
    int stream;
    int64_t time;
    {
      std::unique_lock lock(wantedMutex_);
      wanted_.wait(lock, [&] { return quit_ || (time_ != kNone && (time_ != done || selected_ != shown || dirty_)); });
      if (quit_) return;
      stream = selected_;
      time = time_;
      dirty_ = false;
    }
    std::lock_guard lock(mutex_);
    auto it = tracks_.find(stream);
    int change = 0;
    const ASS_Image* images = it != tracks_.end() && renderer() ? ass_render_frame(renderer_, it->second, time / 1000, &change) : nullptr;
    if (change || stream != shown) draw(images);
    shown = stream;
    done = time;
  }
}

// libass gives many small one-colour pictures: those that are near one another become one
void Styled::draw(const ASS_Image* images) {
  std::vector<Box> boxes;
  auto near = [](const Box& a, const Box& b, int by) { return a.x0 - by < b.x1 && b.x0 - by < a.x1 && a.y0 - by < b.y1 && b.y0 - by < a.y1; };
  auto add = [&](Box b, int by) {
    for (size_t i = 0; i < boxes.size();) {
      if (!near(boxes[i], b, by)) {
        ++i;
        continue;
      }
      const Box& o = boxes[i];
      b = {std::min(b.x0, o.x0), std::min(b.y0, o.y0), std::max(b.x1, o.x1), std::max(b.y1, o.y1)};
      boxes.erase(boxes.begin() + long(i));
      i = 0;
    }
    boxes.push_back(b);
  };
  for (const ASS_Image* i = images; i; i = i->next)
    if (i->w > 0 && i->h > 0 && (i->color & 255) != 255) add({i->dst_x, i->dst_y, i->dst_x + i->w, i->dst_y + i->h}, 24);
  for (int by = 100; boxes.size() > kBoxes; by *= 2) {
    std::vector<Box> all;
    all.swap(boxes);
    for (const Box& b : all) add(b, by);
  }

  std::vector<Drawn> drawn;
  for (const Box& b : boxes) {
    const int w = b.x1 - b.x0, h = b.y1 - b.y0;
    std::vector<uint8_t> pixels(size_t(w) * size_t(h) * 4); // premultiplied until the end
    for (const ASS_Image* i = images; i; i = i->next) {
      if (i->dst_x < b.x0 || i->dst_y < b.y0 || i->dst_x + i->w > b.x1 || i->dst_y + i->h > b.y1) continue;
      const uint32_t colour[3] = {i->color >> 24, i->color >> 16 & 255, i->color >> 8 & 255}, opacity = 255 - (i->color & 255);
      for (int y = 0; y < i->h; ++y) {
        const uint8_t* from = i->bitmap + y * i->stride;
        uint8_t* to = &pixels[(size_t(i->dst_y - b.y0 + y) * size_t(w) + size_t(i->dst_x - b.x0)) * 4];
        for (int x = 0; x < i->w; ++x, to += 4) {
          const uint32_t a = from[x] * opacity / 255;
          if (!a) continue;
          for (int c = 0; c < 3; ++c) to[c] = uint8_t((colour[c] * a + to[c] * (255 - a)) / 255);
          to[3] = uint8_t(a + to[3] * (255 - a) / 255);
        }
      }
    }
    uint64_t key = 14695981039346656037u;
    for (size_t i = 0; i + 4 <= pixels.size(); i += 4) {
      uint32_t p;
      std::memcpy(&p, &pixels[i], 4);
      key = (key ^ p) * 1099511628211u;
    }
    Drawn d{key, {{}, b.x0, b.y0, w, h}};
    for (const Drawn& o : drawn_) // the same as before
      if (o.key == key && o.picture.x == b.x0 && o.picture.y == b.y0 && o.picture.width == w && o.picture.height == h) d.picture.uri = o.picture.uri;
    if (d.picture.uri.empty()) {
      for (size_t i = 0; i < pixels.size(); i += 4)
        if (const uint32_t a = pixels[i + 3]; a && a < 255)
          for (size_t c = 0; c < 3; ++c) pixels[i + c] = uint8_t(std::min<uint32_t>(255, pixels[i + c] * 255u / a));
      d.picture.uri = writePicture(png(pixels.data(), w * 4, w, h, nullptr));
    }
    if (!d.picture.uri.empty()) drawn.push_back(std::move(d));
  }

  std::lock_guard lock(wantedMutex_);
  for (const Drawn& o : drawn_)
    if (std::none_of(drawn.begin(), drawn.end(), [&](const Drawn& d) { return d.picture.uri == o.picture.uri; })) old_.push_back(o.picture.uri);
  while (old_.size() > kOldFiles) { // (JS may still be loading the last ones)
    removePicture(old_.front());
    old_.pop_front();
  }
  drawn_ = std::move(drawn);
  screen_ = {canvasWidth_, canvasHeight_, {}};
  for (const Drawn& d : drawn_) screen_.pictures.push_back(d.picture);
}

} // namespace direct
