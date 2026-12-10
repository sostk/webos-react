# Patches for this package's build

`scripts/build.sh` applies these to a copy of Lightwebview (at `engine.lock`'s commit) and of the
dependencies its `tools/fetch-deps.sh` pins, after Lightwebview's own patches. They leave out of
`liblightwebview.so` what lexbor and the runtime already provide, and they are switched on by the
definitions `native/CMakeLists.txt` sets; without them the code builds as upstream's.

| Patch | Switch | What it does | Saves |
|---|---|---|---|
| `litehtml/0001-no-gumbo.patch` | `LITEHTML_NO_GUMBO` | Leaves out litehtml's HTML parser (gumbo) and its legacy encoding tables: lexbor parses the HTML and the engine builds litehtml's element tree itself. Style sheets get a small UTF-8 repair instead of the encoding decoder. | ~370 KB |
| `lexbor/0001-url-utf8-only-external-idna.patch` | `LXB_URL_UTF8_ONLY`, `LXB_URL_EXTERNAL_IDNA` | lexbor's URL parser works in UTF-8 only (the engine never asks for another encoding), and converts non-ASCII host names with `lxb_url_idna_to_ascii_external()`, which the bridge sends to the runtime (the TV's ICU). Its encoding and Unicode tables drop out of the link. | ~1.6 MB |
| `lightwebview/0001-external-http.patch` | `LWV_EXTERNAL_HTTP` | The engine's requests go through `external_http_perform()`, which the bridge sends to the runtime's HTTP (the TV's libcurl, with the runtime's OpenSSL thread locks), instead of loading libcurl itself. The engine follows redirects one hop at a time, so each hop gets its cookies and keeps its Set-Cookie (with libcurl following them, a cookie set by a redirect was not sent on). | small |

The library went from 4.2 MB to 2.2 MB (stripped, for the TV). What stays: QuickJS-ng (the page's
JavaScript: Hermes runs no `with` or ES modules, and the engine's DOM bindings are QuickJS's), lexbor's
HTML parser and DOM, litehtml's CSS and layout, and a static libstdc++ (the runtime exports nothing to
modules, and the TVs' own libstdc++ is too old for C++20).

To change a patch: run `scripts/build.sh` once, edit under `build/src/lightwebview`, and diff that
against a fresh copy.
