// SPDX-License-Identifier: MIT
#include "Player.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <utility>

namespace direct {
namespace {

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr int64_t kSecond = 1000000;
constexpr size_t kQueueBytes = 40 << 20;      // read ahead at most
constexpr int64_t kQueueTime = 20 * kSecond;
constexpr int64_t kLead = 6 * kSecond;        // given to the decoder ahead of the picture on screen
constexpr int64_t kResume = 3 * kSecond / 2;  // queued before playing on after running dry

} // namespace

const char* stateName(State s) {
  static const char* names[] = {"Opening", "Ready", "Playing", "Paused", "Seeking", "Ended", "Error"};
  return names[int(s)];
}

Player::Player(Options o)
    : options_(std::move(o)), source_(options_.source ? std::move(options_.source) : Source::make(options_.uri, options_.limits)), decoder_(std::make_unique<Decoder>(options_.windowId, options_.tv)) {
  source_->setLossless(options_.lossless);
  decoder_->setAudioDelay(options_.audioDelay);
  feeder_ = std::thread([this] { feedThread(); });
}

Player::~Player() {
  {
    std::lock_guard lock(mutex_);
    quit_ = true;
    changed_.notify_all();
  }
  source_->cancel();
  feeder_.join();
  stopReading();
  decoder_->unload();
}

void Player::play() { std::lock_guard lock(mutex_); wanted_.playing = true; wanted_.released = false; changed_.notify_all(); }
void Player::pause() { std::lock_guard lock(mutex_); wanted_.playing = false; wanted_.released = false; changed_.notify_all(); }
void Player::release() { std::lock_guard lock(mutex_); wanted_.playing = false; wanted_.released = true; changed_.notify_all(); }
void Player::setAudio(int s) { std::lock_guard lock(mutex_); wanted_.audio = s; changed_.notify_all(); }
void Player::setSpeed(double s) { std::lock_guard lock(mutex_); wanted_.speed = std::clamp(s, 0.5, 2.0); changed_.notify_all(); }
void Player::setText(int s) { std::lock_guard lock(mutex_); text_ = s; source_->setText(s); }
void Player::seek(int64_t to) {
  std::lock_guard lock(mutex_);
  to = std::max<int64_t>(0, to);
  if (status_.duration != kNone) to = std::min(to, std::max<int64_t>(0, status_.duration - kSecond));
  wanted_.seek = to;
  changed_.notify_all();
}
void Player::setArea(int x, int y, int w, int h) {
  std::lock_guard lock(mutex_);
  int area[] = {x, y, w, h};
  std::copy(area, area + 4, wanted_.area);
  changed_.notify_all();
}

void Player::setTextDelay(int64_t t) { std::lock_guard lock(mutex_); textDelay_ = t; }

Player::Status Player::status() const {
  std::lock_guard lock(mutex_);
  Status s = status_;
  s.loaded = s.position + std::max<int64_t>(0, ahead());
  if (text_ >= 0) {
    s.text = source_->textAt(text_, s.position - textDelay_);
    s.pictures = source_->picturesAt(s.position - textDelay_);
  }
  return s;
}
std::vector<Track> Player::tracks() const {
  std::lock_guard lock(mutex_);
  return tracks_;
}

void Player::fail(const std::string& why) {
  std::lock_guard lock(mutex_);
  if (quit_) return;
  std::printf("[direct] error: %s\n", why.c_str());
  status_.state = State::Error;
  status_.buffering = false;
  status_.error = why;
}

bool Player::full() const { // (locked)
  const size_t bytes = lanes_[0].bytes + lanes_[1].bytes;
  const auto& v = lanes_[0].packets;
  return bytes > kQueueBytes || (v.size() > 1 && v.back().pts - v.front().pts > kQueueTime);
}

int64_t Player::ahead() const { // (locked)
  const auto& v = lanes_[0].packets;
  const int64_t last = v.empty() ? lastFed_ : v.back().pts;
  return last == kNone ? 0 : last - status_.position;
}

void Player::startReading() {
  {
    std::lock_guard lock(mutex_);
    readStop_ = readEnd_ = false;
    readError_.clear();
  }
  reader_ = std::thread([this] { readThread(); });
}

void Player::stopReading() {
  {
    std::lock_guard lock(mutex_);
    readStop_ = true;
    changed_.notify_all();
  }
  if (reader_.joinable()) reader_.join();
  std::lock_guard lock(mutex_);
  for (Lane& l : lanes_) l = {};
}

void Player::readThread() {
  std::deque<Packet> got;
  for (;;) {
    {
      std::unique_lock lock(mutex_);
      changed_.wait(lock, [&] { return readStop_ || quit_ || !full(); });
      if (readStop_ || quit_) return;
    }
    const Source::Read r = source_->read(got);
    std::lock_guard lock(mutex_);
    for (Packet& p : got) {
      Lane& l = lane(p.kind);
      l.bytes += p.data.size();
      l.packets.push_back(std::move(p));
    }
    got.clear();
    if (r == Source::Read::End || r == Source::Read::Failed) {
      readEnd_ = true;
      if (r == Source::Read::Failed) readError_ = source_->error().empty() ? "the file could not be read" : source_->error();
      changed_.notify_all();
      return;
    }
    changed_.notify_all();
  }
}

// To another time, with the decoder kept if it can be.
bool Player::jump(int64_t to, bool reload) {
  stopReading();
  if (!source_->seek(to)) {
    fail("this can't be played from another place");
    return false;
  }
  startReading();
  int64_t first; // the key picture it starts from
  {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return quit_ || readEnd_ || !lanes_[0].packets.empty(); });
    if (quit_) return false;
    first = lanes_[0].packets.empty() ? to : lanes_[0].packets.front().pts;
    status_.position = first;
    lastFed_ = kNone;
  }
  std::string error;
  const bool kept = !reload && decoder_->seek(std::max(first, to)); // pictures before it are decoded, not shown
  std::printf("[direct] to %.3f s from the key picture at %.3f s, decoder %s\n", to / 1e6, first / 1e6, kept ? "kept" : "loaded again");
  if (kept) { // it has to be given all up to there
    std::lock_guard lock(mutex_);
    status_.position = std::max(first, to);
  }
  if (!kept && !decoder_->load(format_, error)) {
    fail(error);
    return false;
  }
  skipTo_ = !kept && to - first > kSecond / 4 ? to : kNone;
  return true;
}

void Player::feedThread() {
  std::string error = Decoder::unavailable();
  if (error.empty() && Decoder::needsWindow() && options_.windowId.empty()) error = "the TV gave no video window";
  if (!error.empty() || !source_->open(options_.uri, options_.headers, options_.tv, error) || !source_->select(-1, format_, error)) return fail(error);
  {
    std::lock_guard lock(mutex_);
    tracks_ = source_->tracks();
    status_.duration = source_->duration();
    status_.audio = source_->audio();
    status_.position = source_->start();
    status_.width = format_.video.width;
    status_.height = format_.video.height;
    status_.state = State::Ready;
  }
  startReading();
  // The decoder is loaded when there is something to play: the app seeks to its start first.
  bool loaded = false, running = false, finished = false, ended = false;
  auto movedAt = Clock::now();
  int64_t seen = kNone;
  double speed = 1;
  for (;;) {
    Wanted want;
    {
      std::unique_lock lock(mutex_);
      if (quit_) return;
      want = wanted_;
      wanted_.seek.reset();
      wanted_.audio.reset();
    }
    decoder_->setArea(want.area[0], want.area[1], want.area[2], want.area[3]);

    if (want.released && loaded) {
      decoder_->unload();
      loaded = running = false;
    }
    bool reload = !loaded;
    if (want.speed != speed) {
      source_->setSpeed(speed = want.speed);
      if (!want.audio) want.audio = source_->audio();
      decoder_->unload();
      loaded = running = false;
      reload = true;
      decoder_->setSpeed(speed);
    } else if (want.audio && *want.audio == source_->audio()) {
      want.audio.reset();
    }
    if (want.audio) {
      stopReading();
      Format next;
      if (source_->select(*want.audio, next, error)) {
        format_ = next;
        reload = true;
      } else {
        std::printf("[direct] audio track: %s\n", error.c_str());
        Format same;
        if (!source_->select(status_.audio, same, error)) return fail(error);
        reload = true;
      }
      {
        std::lock_guard lock(mutex_);
        status_.audio = source_->audio();
      }
      if (!want.seek) want.seek = status_.position;
    }
    if (want.seek && !loaded && !want.playing) { // remembered until it plays
      {
        std::lock_guard lock(mutex_);
        status_.position = *want.seek;
        if (!wanted_.seek) wanted_.seek = want.seek;
      }
      if (want.audio) startReading();
    } else if (want.seek || (want.playing && !loaded && !ended)) {
      {
        std::lock_guard lock(mutex_);
        status_.state = State::Seeking;
      }
      if (!jump(want.seek ? *want.seek : status_.position, reload)) return;
      loaded = true;
      running = !reload && running;
      finished = ended = false;
      seen = kNone;
      movedAt = Clock::now();
      if (reload) running = true; // a fresh load starts by itself
    }

    if (loaded && !ended) {
      bool dry, enough, over;
      decoder_->poll();
      if (skipTo_ != kNone && decoder_->position() != kNone) { // it has begun, and can seek
        const int64_t to = std::exchange(skipTo_, kNone);
        if (want.playing && decoder_->canSeek()) {
          if (!jump(to, false)) return;
          finished = false;
        }
      }
      int64_t shown = decoder_->position();
      {
        std::lock_guard lock(mutex_);
        if (shown != kNone) status_.position = shown;
        dry = lanes_[0].packets.empty();
        over = readEnd_;
        if (over && !readError_.empty() && dry) error = readError_;
        else error.clear();
        enough = over || ahead() >= kResume || full();
        // the decoder has little left to show, and there is nothing to give it
        const bool starving = dry && !over && lastFed_ != kNone && lastFed_ - status_.position < kSecond / 2;
        status_.buffering = want.playing && (starving || (status_.buffering && !enough));
        status_.state = want.playing ? State::Playing : State::Paused;
      }
      if (std::string e = decoder_->error(); !e.empty()) return fail(e);
      if (!error.empty()) return fail(error);
      const bool run = want.playing && !status_.buffering;
      if (run != running) {
        decoder_->pause(!run);
        running = run;
        movedAt = Clock::now();
      }
      if (shown != seen) {
        seen = shown;
        movedAt = Clock::now();
      }

      bool fedAny = false;
      for (Lane& l : lanes_) {
        for (int i = 0; i < 16; ++i) {
          Packet p;
          {
            std::lock_guard lock(mutex_);
            if (l.packets.empty() || l.packets.front().pts > status_.position + kLead) break;
            p = std::move(l.packets.front());
            l.packets.pop_front();
            l.bytes -= p.data.size();
          }
          const Decoder::Fed fed = decoder_->feed(p);
          std::lock_guard lock(mutex_);
          if (fed == Decoder::Fed::Yes) {
            fedAny = true;
            if (p.kind == Kind::Video) lastFed_ = std::max(lastFed_, p.pts);
            changed_.notify_all();
            continue;
          }
          l.bytes += p.data.size();
          l.packets.push_front(std::move(p));
          if (fed == Decoder::Fed::Failed) {
            error = "the TV's decoder stopped taking the stream";
          }
          break;
        }
        if (!error.empty()) return fail(error);
      }
      {
        std::unique_lock lock(mutex_);
        const bool all = readEnd_ && lanes_[0].packets.empty() && lanes_[1].packets.empty();
        if (all && !finished) {
          finished = true;
          lock.unlock();
          decoder_->finish();
          lock.lock();
        }
        const bool still = running && Clock::now() - movedAt > milliseconds(1500);
        if (finished && (decoder_->ended() || (still && lastFed_ != kNone && lastFed_ - status_.position < 2 * kSecond))) {
          ended = true;
          status_.state = State::Ended;
          status_.buffering = false;
          std::printf("[direct] the end, at %.3f s\n", status_.position / 1e6);
        } else if (running && !status_.buffering && Clock::now() - movedAt > std::chrono::seconds(20)) {
          lock.unlock();
          return fail("the TV's decoder shows no picture");
        }
      }
      if (fedAny) continue;
    }
    std::unique_lock lock(mutex_);
    if (!quit_) changed_.wait_for(lock, milliseconds(loaded && !ended ? 10 : 50));
  }
}

} // namespace direct
