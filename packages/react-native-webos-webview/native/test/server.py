# SPDX-License-Identifier: MIT
# The pages test.cpp loads over HTTP: a redirect that sets a cookie, a page that reads it and posts a
# form, and the 303 after the POST. Prints its port, then serves until killed.
import http.server
import sys

PAGE = b"""<!doctype html><html><head><title>Served</title></head><body>
<form method="post" action="/post"><input name="who" value="ana"></form>
<script>
  ReactNativeWebView.postMessage('cookie ' + document.cookie);
  if (!location.search.includes('posted')) setTimeout(() => document.forms[0].submit(), 10);
  else ReactNativeWebView.postMessage('after post ' + location.search);
</script></body></html>"""


class Handler(http.server.BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def send(self, status, headers, body=b""):
        self.send_response(status)
        for k, v in headers:
            self.send_header(k, v)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/start":
            self.send(302, [("Location", "/page"), ("Set-Cookie", "seen=yes; Path=/")])
        elif self.path.startswith("/page"):
            ok = "seen=yes" in self.headers.get("Cookie", "")
            self.send(200, [("Content-Type", "text/html")], PAGE if ok else b"<script>ReactNativeWebView.postMessage('no cookie')</script>")
        else:
            self.send(404, [])

    def do_POST(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", 0))).decode()
        ok = self.path == "/post" and body == "who=ana" and "seen=yes" in self.headers.get("Cookie", "")
        self.send(303, [("Location", "/page?posted=" + ("ok" if ok else "bad"))])


server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Handler)
print(server.server_address[1], flush=True)
server.serve_forever()
