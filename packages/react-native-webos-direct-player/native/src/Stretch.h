// SPDX-License-Identifier: MIT
//
// Sound made faster or slower at the same pitch (WSOLA): pieces of 20 ms, taken further apart or closer
// together, each moved a little to where it best goes on from the one before.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace direct {

class Stretch {
 public:
  void start(int channels, int rate, double speed) {
    speed_ = speed;
    piece_ = size_t(rate / 50);
    search_ = size_t(rate / 66);
    in_.assign(size_t(channels), {});
    tail_.assign(size_t(channels), {});
    at_ = 0;
  }
  // `out` gets one list per channel, about 1/speed as long
  void process(const float* const* samples, size_t n, std::vector<std::vector<float>>& out) {
    out.assign(in_.size(), {});
    for (size_t c = 0; c < in_.size(); ++c) in_[c].insert(in_[c].end(), samples[c], samples[c] + n);
    for (;;) {
      const size_t from = size_t(at_);
      if (from + search_ + 2 * piece_ > in_[0].size()) break;
      const bool first = tail_[0].empty();
      const size_t best = from + (first ? 0 : match(from));
      for (size_t c = 0; c < in_.size(); ++c) {
        const float* s = in_[c].data() + best;
        for (size_t i = 0; i < piece_; ++i) {
          const float t = float(i) / float(piece_);
          out[c].push_back(first ? s[i] : tail_[c][i] * (1 - t) + s[i] * t);
        }
        tail_[c].assign(s + piece_, s + 2 * piece_);
      }
      at_ += double(piece_) * speed_;
    }
    const size_t done = std::min(size_t(at_), in_[0].size());
    for (auto& c : in_) c.erase(c.begin(), c.begin() + long(done));
    at_ -= double(done);
  }

 private:
  // how far from `from` is most like the sound that would have come next
  size_t match(size_t from) const {
    size_t best = 0;
    float most = -2;
    for (size_t d = 0; d < search_; d += 4) {
      float both = 0, one = 1e-9f, two = 1e-9f;
      for (size_t c = 0; c < std::min<size_t>(in_.size(), 3); ++c) // (left, right, and the centre of 5.1)
        for (size_t i = 0; i < piece_; i += 4) {
          const float a = tail_[c][i], b = in_[c][from + d + i];
          both += a * b;
          one += a * a;
          two += b * b;
        }
      const float like = both / std::sqrt(one * two);
      if (like > most) {
        most = like;
        best = d;
      }
    }
    return best;
  }
  double speed_ = 1, at_ = 0;
  size_t piece_ = 0, search_ = 0;
  std::vector<std::vector<float>> in_, tail_;
};

} // namespace direct
