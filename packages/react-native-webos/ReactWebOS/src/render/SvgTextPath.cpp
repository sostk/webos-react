#include "SvgTextPath.h"
#include "../text/TextLayout.h"
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace facebook::react;

namespace rnwebos {

namespace {

using Pt = std::pair<float, float>;

struct PathReader {
  const std::string& d;
  size_t i = 0;
  void skip() {
    while (i < d.size() && (std::isspace(static_cast<unsigned char>(d[i])) || d[i] == ',')) ++i;
  }
  bool number(float& out) {
    skip();
    if (i >= d.size()) return false;
    char c = d[i];
    if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '+' || c == '.')) return false;
    const char* start = d.c_str() + i;
    char* end = nullptr;
    out = std::strtof(start, &end);
    if (end == start) return false;
    i += size_t(end - start);
    return true;
  }
  bool flag(float& out) { // arc flags may be written without separators ("a1 1 0 01 1 1")
    skip();
    if (i < d.size() && (d[i] == '0' || d[i] == '1')) { out = float(d[i++] - '0'); return true; }
    return false;
  }
};

void cubic(std::vector<Pt>& out, Pt p0, Pt p1, Pt p2, Pt p3) {
  const int n = 16;
  for (int k = 1; k <= n; ++k) {
    float t = float(k) / n, u = 1 - t;
    float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, e = t * t * t;
    out.push_back({a * p0.first + b * p1.first + c * p2.first + e * p3.first,
                   a * p0.second + b * p1.second + c * p2.second + e * p3.second});
  }
}

// SVG arc (endpoint form) -> points, by its centre form (SVG 1.1 implementation notes, F.6.5)
void arc(std::vector<Pt>& out, Pt p0, float rx, float ry, float phiDeg, bool large, bool sweep, Pt p1) {
  if (rx == 0 || ry == 0) { out.push_back(p1); return; }
  rx = std::abs(rx); ry = std::abs(ry);
  const float phi = phiDeg * float(M_PI) / 180, cp = std::cos(phi), sp = std::sin(phi);
  const float dx = (p0.first - p1.first) / 2, dy = (p0.second - p1.second) / 2;
  const float x1 = cp * dx + sp * dy, y1 = -sp * dx + cp * dy;
  float lambda = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry);
  if (lambda > 1) { rx *= std::sqrt(lambda); ry *= std::sqrt(lambda); }
  float num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1;
  float den = rx * rx * y1 * y1 + ry * ry * x1 * x1;
  float co = den > 0 ? std::sqrt(std::max(0.0f, num / den)) : 0;
  if (large == sweep) co = -co;
  const float cxp = co * rx * y1 / ry, cyp = -co * ry * x1 / rx;
  const float cx = cp * cxp - sp * cyp + (p0.first + p1.first) / 2, cy = sp * cxp + cp * cyp + (p0.second + p1.second) / 2;
  auto ang = [](float ux, float uy, float vx, float vy) {
    return std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
  };
  const float t1 = ang(1, 0, (x1 - cxp) / rx, (y1 - cyp) / ry);
  float dt = ang((x1 - cxp) / rx, (y1 - cyp) / ry, (-x1 - cxp) / rx, (-y1 - cyp) / ry);
  if (!sweep && dt > 0) dt -= 2 * float(M_PI);
  else if (sweep && dt < 0) dt += 2 * float(M_PI);
  const int n = std::max(4, int(std::ceil(std::abs(dt) / (float(M_PI) / 16))));
  for (int k = 1; k <= n; ++k) {
    float t = t1 + dt * k / n;
    float x = rx * std::cos(t), y = ry * std::sin(t);
    out.push_back({cp * x - sp * y + cx, sp * x + cp * y + cy});
  }
}

std::string escape(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else o += c;
  }
  return o;
}

} // namespace

std::vector<std::vector<Pt>> flattenSvgPath(const std::string& d) {
  std::vector<std::vector<Pt>> paths;
  PathReader r{d};
  Pt cur{0, 0}, start{0, 0}, ctrl{0, 0};
  char cmd = 0, last = 0;
  auto current = [&]() -> std::vector<Pt>& {
    if (paths.empty()) paths.push_back({cur});
    return paths.back();
  };
  while (true) {
    r.skip();
    if (r.i >= d.size()) break;
    if (std::isalpha(static_cast<unsigned char>(d[r.i]))) cmd = d[r.i++];
    else if (!cmd) break;
    const bool rel = std::islower(static_cast<unsigned char>(cmd));
    const char C = char(std::toupper(static_cast<unsigned char>(cmd)));
    const float ox = rel ? cur.first : 0, oy = rel ? cur.second : 0;
    float a[7];
    auto read = [&](int n) {
      for (int k = 0; k < n; ++k)
        if (!r.number(a[k])) return false;
      return true;
    };
    if (C == 'Z') {
      if (!paths.empty() && !paths.back().empty()) paths.back().push_back(start);
      cur = start;
      last = 'Z';
      cmd = 0; // (no implicit repeat)
      continue;
    }
    if (C == 'M') {
      if (!read(2)) break;
      cur = {ox + a[0], oy + a[1]};
      start = cur;
      paths.push_back({cur});
      cmd = rel ? 'l' : 'L'; // pairs after a moveto are linetos
      last = 'M';
      continue;
    }
    std::vector<Pt>& pts = current();
    if (C == 'L') {
      if (!read(2)) break;
      cur = {ox + a[0], oy + a[1]};
      pts.push_back(cur);
    } else if (C == 'H') {
      if (!read(1)) break;
      cur.first = ox + a[0];
      pts.push_back(cur);
    } else if (C == 'V') {
      if (!read(1)) break;
      cur.second = oy + a[0];
      pts.push_back(cur);
    } else if (C == 'C' || C == 'S') {
      Pt c1, c2, e;
      if (C == 'C') {
        if (!read(6)) break;
        c1 = {ox + a[0], oy + a[1]}; c2 = {ox + a[2], oy + a[3]}; e = {ox + a[4], oy + a[5]};
      } else {
        if (!read(4)) break;
        c1 = (last == 'C' || last == 'S') ? Pt{2 * cur.first - ctrl.first, 2 * cur.second - ctrl.second} : cur;
        c2 = {ox + a[0], oy + a[1]}; e = {ox + a[2], oy + a[3]};
      }
      cubic(pts, cur, c1, c2, e);
      ctrl = c2;
      cur = e;
    } else if (C == 'Q' || C == 'T') {
      Pt q, e;
      if (C == 'Q') {
        if (!read(4)) break;
        q = {ox + a[0], oy + a[1]}; e = {ox + a[2], oy + a[3]};
      } else {
        if (!read(2)) break;
        q = (last == 'Q' || last == 'T') ? Pt{2 * cur.first - ctrl.first, 2 * cur.second - ctrl.second} : cur;
        e = {ox + a[0], oy + a[1]};
      }
      Pt c1{cur.first + 2.0f / 3 * (q.first - cur.first), cur.second + 2.0f / 3 * (q.second - cur.second)};
      Pt c2{e.first + 2.0f / 3 * (q.first - e.first), e.second + 2.0f / 3 * (q.second - e.second)};
      cubic(pts, cur, c1, c2, e);
      ctrl = q;
      cur = e;
    } else if (C == 'A') {
      if (!r.number(a[0]) || !r.number(a[1]) || !r.number(a[2]) || !r.flag(a[3]) || !r.flag(a[4]) ||
          !r.number(a[5]) || !r.number(a[6]))
        break;
      Pt e{ox + a[5], oy + a[6]};
      arc(pts, cur, a[0], a[1], a[2], a[3] != 0, a[4] != 0, e);
      cur = e;
    } else {
      break; // unknown command: stop where it is
    }
    last = C;
  }
  return paths;
}

std::string layTextOnPath(const TextOnPath& t, const std::string& d) {
  // the path: its first subpath, as a polyline with lengths
  auto subpaths = flattenSvgPath(d);
  if (subpaths.empty() || subpaths[0].size() < 2 || t.text.empty()) return {};
  const auto& pts = subpaths[0];
  std::vector<float> acc{0};
  for (size_t k = 1; k < pts.size(); ++k)
    acc.push_back(acc.back() + std::hypot(pts[k].first - pts[k - 1].first, pts[k].second - pts[k - 1].second));
  const float length = acc.back();
  if (length <= 0) return {};
  // point and angle (degrees) at distance s
  auto at = [&](float s, float& x, float& y, float& deg) {
    size_t k = size_t(std::upper_bound(acc.begin(), acc.end(), s) - acc.begin());
    k = std::clamp<size_t>(k, 1, pts.size() - 1);
    while (k < pts.size() - 1 && acc[k] == acc[k - 1]) ++k;
    const float seg = acc[k] - acc[k - 1], f = seg > 0 ? (s - acc[k - 1]) / seg : 0;
    x = pts[k - 1].first + (pts[k].first - pts[k - 1].first) * f;
    y = pts[k - 1].second + (pts[k].second - pts[k - 1].second) * f;
    deg = std::atan2(pts[k].second - pts[k - 1].second, pts[k].first - pts[k - 1].first) * 180 / float(M_PI);
  };

  // the text's pen positions, by our layout (one line)
  TextAttributes attrs = TextAttributes::defaultTextAttributes();
  attrs.fontSize = t.fontSize;
  if (!t.fontFamily.empty()) attrs.fontFamily = t.fontFamily;
  if (t.fontWeight == "bold" || std::atoi(t.fontWeight.c_str()) >= 600) attrs.fontWeight = FontWeight::Bold;
  if (t.fontStyle == "italic" || t.fontStyle == "oblique") attrs.fontStyle = FontStyle::Italic;
  AttributedString as;
  AttributedString::Fragment f;
  f.string = t.text;
  f.textAttributes = attrs;
  as.appendFragment(std::move(f));
  ParagraphAttributes para;
  para.maximumNumberOfLines = 1;
  const TextLayoutResult layout = layoutParagraph(as, para, 1e6f, 1);
  const float total = layout.width;

  // the characters (code points) and where each starts
  std::vector<std::string> chars;
  for (size_t i = 0; i < t.text.size();) {
    size_t n = 1;
    unsigned char c = static_cast<unsigned char>(t.text[i]);
    if (c >= 0xF0) n = 4; else if (c >= 0xE0) n = 3; else if (c >= 0xC0) n = 2;
    chars.push_back(t.text.substr(i, n));
    i += n;
  }
  std::vector<float> xs;
  for (int i = 0; i <= int(chars.size()); ++i) xs.push_back(caretPosition(layout, i).x);
  if (!chars.empty()) xs.back() = std::max(xs.back(), total);

  float start = 0;
  if (!t.startOffset.empty()) {
    start = std::strtof(t.startOffset.c_str(), nullptr);
    if (t.startOffset.back() == '%') start = start / 100 * length;
  }
  if (t.anchor == "middle") start -= total / 2;
  else if (t.anchor == "end") start -= total;

  std::string out;
  char buf[160];
  for (size_t i = 0; i < chars.size(); ++i) {
    const float adv = xs[i + 1] - xs[i];
    if (chars[i] == " " || adv <= 0) continue;
    const float mid = start + xs[i] + adv / 2;
    if (mid < 0 || mid > length) continue; // off the path: not drawn
    float x, y, deg;
    at(mid, x, y, deg);
    const float rad = deg * float(M_PI) / 180;
    x -= std::cos(rad) * adv / 2;
    y -= std::sin(rad) * adv / 2;
    std::snprintf(buf, sizeof buf, " transform=\"translate(%.2f %.2f) rotate(%.2f)\">", double(x), double(y), double(deg));
    out += "<text " + t.attrs + buf + escape(chars[i]) + "</text>";
  }
  return out;
}

} // namespace rnwebos
