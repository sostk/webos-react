#include "IntlModule.h"

#include "unicode/ulistformatter.h"
#include "unicode/uloc.h"
#include "unicode/upluralrules.h"
#include "unicode/ureldatefmt.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using namespace facebook;
using facebook::react::TurboModule;

namespace rnwebos {
namespace {

std::u16string toU16(const std::string& s) {
  std::u16string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    char32_t cp;
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
    if (i + n > s.size()) break;
    cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
    for (int k = 1; k < n; ++k) cp = (cp << 6) | (s[i + k] & 0x3F);
    i += n;
    if (cp >= 0x10000) {
      cp -= 0x10000;
      out.push_back(char16_t(0xD800 + (cp >> 10)));
      out.push_back(char16_t(0xDC00 + (cp & 0x3FF)));
    } else {
      out.push_back(char16_t(cp));
    }
  }
  return out;
}

std::string toU8(const char16_t* s, size_t len) {
  std::string out;
  for (size_t i = 0; i < len; ++i) {
    char32_t cp = s[i];
    if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < len) cp = 0x10000 + ((cp - 0xD800) << 10) + (s[++i] - 0xDC00);
    if (cp < 0x80) out.push_back(char(cp));
    else if (cp < 0x800) { out.push_back(char(0xC0 | (cp >> 6))); out.push_back(char(0x80 | (cp & 0x3F))); }
    else if (cp < 0x10000) {
      out.push_back(char(0xE0 | (cp >> 12))); out.push_back(char(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(char(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(char(0xF0 | (cp >> 18))); out.push_back(char(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(char(0x80 | ((cp >> 6) & 0x3F))); out.push_back(char(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

// BCP 47 tag -> ICU locale ID
std::string icuId(const std::string& tag) {
  char id[ULOC_FULLNAME_CAPACITY] = {};
  UErrorCode status = U_ZERO_ERROR;
  int32_t n = uloc_forLanguageTag(tag.c_str(), id, sizeof id, nullptr, &status);
  return U_SUCCESS(status) && n > 0 ? std::string(id, size_t(n)) : tag;
}

// a UTF-16 result of an ICU call that fills a buffer (preflight on overflow)
template <typename F>
jsi::Value u16Result(jsi::Runtime& rt, F call) {
  std::u16string buf(128, u'\0');
  UErrorCode status = U_ZERO_ERROR;
  int32_t n = call(buf.data(), int32_t(buf.size()), &status);
  if (status == U_BUFFER_OVERFLOW_ERROR) {
    status = U_ZERO_ERROR;
    buf.resize(size_t(n));
    n = call(buf.data(), n, &status);
  }
  if (U_FAILURE(status)) return jsi::Value::null();
  return jsi::String::createFromUtf8(rt, toU8(buf.data(), size_t(n)));
}

std::mutex g_mutex;

} // namespace

IntlModule::IntlModule(std::shared_ptr<react::CallInvoker> jsInvoker) : TurboModule(kModuleName, std::move(jsInvoker)) {
  // pluralSelect(locale, 'cardinal' | 'ordinal', n): 'zero' | 'one' | 'two' | 'few' | 'many' | 'other'
  methodMap_["pluralSelect"] = MethodMetadata{3, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 3) return jsi::Value::null();
    std::string locale = icuId(a[0].asString(rt).utf8(rt));
    bool ordinal = a[1].asString(rt).utf8(rt) == "ordinal";
    std::lock_guard lock(g_mutex);
    static std::map<std::string, UPluralRules*> cache;
    std::string key = locale + (ordinal ? "/o" : "/c");
    UPluralRules*& rules = cache[key];
    UErrorCode status = U_ZERO_ERROR;
    if (!rules) rules = uplrules_openForType(locale.c_str(), ordinal ? UPLURAL_TYPE_ORDINAL : UPLURAL_TYPE_CARDINAL, &status);
    if (!rules) return jsi::Value::null();
    double value = a[2].asNumber();
    return u16Result(rt, [&](UChar* buf, int32_t cap, UErrorCode* st) { return uplrules_select(rules, value, buf, cap, st); });
  }};
  // relativeTime(locale, 'long' | 'short' | 'narrow', numeric 'always' | 'auto', value, unit): ICU 57+, else null
  methodMap_["relativeTime"] = MethodMetadata{5, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 5) return jsi::Value::null();
    std::string locale = icuId(a[0].asString(rt).utf8(rt));
    std::string style = a[1].asString(rt).utf8(rt);
    bool numeric = a[2].asString(rt).utf8(rt) == "always";
    double value = a[3].asNumber();
    std::string unit = a[4].asString(rt).utf8(rt);
    static const std::map<std::string, URelativeDateTimeUnit> units = {
        {"year", UDAT_REL_UNIT_YEAR}, {"quarter", UDAT_REL_UNIT_QUARTER}, {"month", UDAT_REL_UNIT_MONTH},
        {"week", UDAT_REL_UNIT_WEEK}, {"day", UDAT_REL_UNIT_DAY}, {"hour", UDAT_REL_UNIT_HOUR},
        {"minute", UDAT_REL_UNIT_MINUTE}, {"second", UDAT_REL_UNIT_SECOND}};
    auto u = units.find(unit);
    if (u == units.end()) return jsi::Value::null();
    std::lock_guard lock(g_mutex);
    static std::map<std::string, URelativeDateTimeFormatter*> cache;
    URelativeDateTimeFormatter*& f = cache[locale + "/" + style];
    if (!f) {
      UErrorCode status = U_ZERO_ERROR;
      f = ureldatefmt_open(locale.c_str(), nullptr,
                           style == "narrow" ? UDAT_STYLE_NARROW : style == "short" ? UDAT_STYLE_SHORT : UDAT_STYLE_LONG,
                           UDISPCTX_CAPITALIZATION_NONE, &status);
      if (U_FAILURE(status)) f = nullptr;
    }
    if (!f) return jsi::Value::null();
    return u16Result(rt, [&](UChar* buf, int32_t cap, UErrorCode* st) {
      return numeric ? ureldatefmt_formatNumeric(f, value, u->second, buf, cap, st)
                     : ureldatefmt_format(f, value, u->second, buf, cap, st);
    });
  }};
  // listFormat(locale, 'conjunction' | 'disjunction' | 'unit', 'long' | 'short' | 'narrow', items):
  // ICU 67+ for every type and style, 57+ for conjunction/long; else null
  methodMap_["listFormat"] = MethodMetadata{4, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 4) return jsi::Value::null();
    std::string locale = icuId(a[0].asString(rt).utf8(rt));
    std::string type = a[1].asString(rt).utf8(rt), style = a[2].asString(rt).utf8(rt);
    auto array = a[3].asObject(rt).asArray(rt);
    std::vector<std::u16string> items;
    for (size_t i = 0, len = array.size(rt); i < len; ++i)
      items.push_back(toU16(array.getValueAtIndex(rt, i).asString(rt).utf8(rt)));
    std::vector<const UChar*> ptrs;
    std::vector<int32_t> lens;
    for (auto& s : items) { ptrs.push_back(s.data()); lens.push_back(int32_t(s.size())); }
    std::lock_guard lock(g_mutex);
    UErrorCode status = U_ZERO_ERROR;
    UListFormatter* f = ulistfmt_openForType(locale.c_str(),
        type == "disjunction" ? ULISTFMT_TYPE_OR : type == "unit" ? ULISTFMT_TYPE_UNITS : ULISTFMT_TYPE_AND,
        style == "narrow" ? ULISTFMT_WIDTH_NARROW : style == "short" ? ULISTFMT_WIDTH_SHORT : ULISTFMT_WIDTH_WIDE, &status);
    if (!f && type == "conjunction" && style == "long") {
      status = U_ZERO_ERROR;
      f = ulistfmt_open(locale.c_str(), &status);
    }
    if (!f) return jsi::Value::null();
    auto result = u16Result(rt, [&](UChar* buf, int32_t cap, UErrorCode* st) {
      return ulistfmt_format(f, ptrs.data(), lens.data(), int32_t(ptrs.size()), buf, cap, st);
    });
    ulistfmt_close(f);
    return result;
  }};
  // likelySubtags(tag, maximize): 'en' -> 'en-Latn-US' (maximize) or back (minimize)
  methodMap_["likelySubtags"] = MethodMetadata{2, [](jsi::Runtime& rt, TurboModule&, const jsi::Value* a, size_t n) -> jsi::Value {
    if (n < 2) return jsi::Value::null();
    std::string id = icuId(a[0].asString(rt).utf8(rt));
    char out[ULOC_FULLNAME_CAPACITY] = {}, tag[ULOC_FULLNAME_CAPACITY] = {};
    UErrorCode status = U_ZERO_ERROR;
    if (a[1].getBool()) uloc_addLikelySubtags(id.c_str(), out, sizeof out, &status);
    else uloc_minimizeSubtags(id.c_str(), out, sizeof out, &status);
    if (U_FAILURE(status)) return jsi::Value::null();
    int32_t len = uloc_toLanguageTag(out, tag, sizeof tag, false, &status);
    if (U_FAILURE(status) || len <= 0) return jsi::Value::null();
    return jsi::String::createFromUtf8(rt, std::string(tag, size_t(len)));
  }};
}

} // namespace rnwebos
