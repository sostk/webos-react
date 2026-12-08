// npm run test:native
#include "../src/platform/StreamUrls.h"
#include <cstdio>
#include <string>
using namespace rnwebos::StreamUrls;

static int failed = 0;
static void same(const std::string& got, const std::string& want) {
  if (got == want) return;
  ++failed;
  std::printf("got:\n%s\nwant:\n%s\n", got.c_str(), want.c_str());
}

int main() {
  const std::string base = "https://a.com/v/x/main.m3u8?t=1/2", P = "http://l/p/T/";
  same(resolve(base, "seg.ts?a=b"), "https://a.com/v/x/seg.ts?a=b");
  same(resolve(base, "../y/./s.ts"), "https://a.com/v/y/s.ts");
  same(resolve(base, "/r.ts"), "https://a.com/r.ts");
  same(resolve(base, "//b.com/r.ts"), "https://b.com/r.ts");
  same(resolve(base, "?q=1"), "https://a.com/v/x/main.m3u8?q=1");
  same(resolve("https://a.com", "s.ts"), "https://a.com/s.ts");
  same(resolve(base, "data:text/plain,a"), "data:text/plain,a");
  same(proxied(P, "HTTPS://a.com:8/x"), P + "https/a.com:8/x");
  same(proxied(P, "skd://k"), "skd://k");
  same(unproxied("https/a.com/x?u=http://b"), "https://a.com/x?u=http://b");
  same(unproxied("file/etc"), "");
  same(rewriteHls("#EXTM3U\r\n#EXT-X-KEY:METHOD=AES-128,URI=\"/k?i=1\",IV=0x1\r\n#EXTINF:4,a\r\ns.ts\r\n\nhttp://b.com/t.ts", base, P),
       "#EXTM3U\n#EXT-X-KEY:METHOD=AES-128,URI=\"" + P + "https/a.com/k?i=1\",IV=0x1\n#EXTINF:4,a\n" + P +
       "https/a.com/v/x/s.ts\n\n" + P + "http/b.com/t.ts\n");
  const std::string mpd = "https://a.com/d/m.mpd?x=1&y=2";
  same(rewriteDash("<?xml version=\"1.0\"?><MPD a=\"b\"><Period><S media=\"$Number$.m4s\" initialization='/i.mp4' mediaRange=\"0-1\"/>"
                   "<BaseURL>r/</BaseURL></Period></MPD>", mpd, P),
       "<?xml version=\"1.0\"?><MPD a=\"b\"><BaseURL>" + P + "https/a.com/d/</BaseURL><Period><S media=\"$Number$.m4s\" initialization='" + P +
       "https/a.com/i.mp4' mediaRange=\"0-1\"/><BaseURL>r/</BaseURL></Period></MPD>");
  same(rewriteDash("<MPD><BaseURL>../c/</BaseURL><Period><BaseURL>https://b.com/z/</BaseURL></Period></MPD>", mpd, P),
       "<MPD><BaseURL>" + P + "https/a.com/c/</BaseURL><Period><BaseURL>" + P + "https/b.com/z/</BaseURL></Period></MPD>");
  if (!isHls("\xEF\xBB\xBF#EXTM3U\n") || isHls("x") || !isDash("<?xml?>\n<MPD>") || isDash("<html>")) ++failed, std::puts("detection");
  std::puts(failed ? "FAILED" : "ok");
  return failed != 0;
}
