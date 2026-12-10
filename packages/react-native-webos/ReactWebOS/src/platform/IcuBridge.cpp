// ICU for Hermes's Intl, from the TV's own ICU.
//
// Every webOS ships ICU (webOS 1-2: 50, 3: 53, 4: 57, 5-6: 62, 22-23: 66, 24-25: 70, 26: 74) with
// its full locale data, as /usr/lib/libicu{uc,i18n,data}.so.<major>, with the major version
// appended to every symbol (udat_open_62). Hermes is built against ICU's C API without that
// renaming (U_DISABLE_RENAMING, no C++ API), so it calls plain udat_open(): defined here, each
// forwards to <name>_<major> in whichever ICU the TV has, loaded on first use. A function the TV's
// ICU lacks fails with U_UNSUPPORTED_ERROR, or is emulated from older API (uloc_openAvailableByType).
// The C API's types and enum values are stable across these versions.
//
// ICU's default locale and time zone are set from the TV's settings when ICU loads: the app's
// jail has no /etc/localtime, and ICU would otherwise take the process's "C" locale.
#include "unicode/ucal.h"
#include "unicode/ucol.h"
#include "unicode/udat.h"
#include "unicode/udatpg.h"
#include "unicode/uenum.h"
#include "unicode/uloc.h"
#include "unicode/ucurr.h"
#include "unicode/unum.h"
#include "unicode/unumberformatter.h"
#include "unicode/unumsys.h"
#include "unicode/uversion.h"
#include "unicode/ufieldpositer.h"
#include "unicode/ustring.h"
#include "unicode/ulistformatter.h"
#include "unicode/upluralrules.h"
#include "unicode/ureldatefmt.h"

#include <dirent.h>
#include <dlfcn.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include <folly/json.h>

namespace rnwebos::icu {
namespace {

struct Icu {
  void* uc = nullptr;
  void* i18n = nullptr;
  int major = 0;

  void* sym(const char* name) const {
    if (!major) return nullptr;
    std::string versioned = std::string(name) + "_" + std::to_string(major);
    void* p = dlsym(i18n, versioned.c_str());
    if (!p) p = dlsym(uc, versioned.c_str());
    return p;
  }
};

// the highest libicui18n.so.<major> in /usr/lib (one per firmware)
int findMajor() {
  int best = 0;
  if (DIR* d = opendir("/usr/lib")) {
    while (dirent* e = readdir(d)) {
      int major = 0;
      char tail = 0;
      if (std::sscanf(e->d_name, "libicui18n.so.%d%c", &major, &tail) == 1 && major > best) best = major;
    }
    closedir(d);
  }
  return best;
}

std::string readFile(const char* path) {
  std::ifstream f(path);
  std::stringstream s;
  s << f.rdbuf();
  return s.str();
}

void applyTvDefaults(const Icu& icu);

const Icu& get() {
  static const Icu icu = [] {
    Icu r;
    int major = findMajor();
    if (!major) {
      std::fprintf(stderr, "[intl] no ICU in /usr/lib: Intl unavailable\n");
      return r;
    }
    std::string n = std::to_string(major);
    r.uc = dlopen(("libicuuc.so." + n).c_str(), RTLD_NOW | RTLD_GLOBAL);
    r.i18n = r.uc ? dlopen(("libicui18n.so." + n).c_str(), RTLD_NOW | RTLD_GLOBAL) : nullptr;
    if (!r.uc || !r.i18n) {
      std::fprintf(stderr, "[intl] ICU %d: %s\n", major, dlerror());
      return r;
    }
    r.major = major;
    std::fprintf(stderr, "[intl] ICU %d\n", major);
    applyTvDefaults(r);
    return r;
  }();
  return icu;
}

template <typename F>
F resolve(const char* name) {
  return reinterpret_cast<F>(get().sym(name));
}

bool unsupported(UErrorCode* status) {
  if (status && U_SUCCESS(*status)) *status = U_UNSUPPORTED_ERROR;
  return false;
}

// The TV's menu language ("en-AU") and time zone ("Australia/Hobart"), as react-native-webos's
// PlatformConstants reads them.
void applyTvDefaults(const Icu& icu) {
  std::string locale, zone;
  try {
    auto prefs = folly::parseJson(readFile("/var/luna/preferences/localeInfo"));
    if (auto* li = prefs.get_ptr("localeInfo"))
      if (auto* ls = li->get_ptr("locales"))
        if (auto* ui = ls->get_ptr("UI"); ui && ui->isString()) locale = ui->asString();
  } catch (...) {
  }
  for (const char* link : {"/var/luna/preferences/localtime", "/etc/localtime"}) {
    char buf[256];
    ssize_t n = readlink(link, buf, sizeof buf - 1);
    if (n <= 0) continue;
    std::string target(buf, size_t(n));
    auto at = target.find("zoneinfo/");
    if (at != std::string::npos) {
      zone = target.substr(at + 9);
      break;
    }
  }
  if (!locale.empty()) {
    auto forTag = reinterpret_cast<int32_t (*)(const char*, char*, int32_t, int32_t*, UErrorCode*)>(icu.sym("uloc_forLanguageTag"));
    auto setDefault = reinterpret_cast<void (*)(const char*, UErrorCode*)>(icu.sym("uloc_setDefault"));
    char id[ULOC_FULLNAME_CAPACITY] = {};
    UErrorCode status = U_ZERO_ERROR;
    if (forTag && setDefault && forTag(locale.c_str(), id, sizeof id, nullptr, &status) > 0 && U_SUCCESS(status))
      setDefault(id, &status);
  }
  if (!zone.empty()) {
    auto setZone = reinterpret_cast<void (*)(const UChar*, UErrorCode*)>(icu.sym("ucal_setDefaultTimeZone"));
    std::u16string id(zone.begin(), zone.end());
    UErrorCode status = U_ZERO_ERROR;
    if (setZone) setZone(id.c_str(), &status);
  }
  std::fprintf(stderr, "[intl] default locale %s, time zone %s\n", locale.empty() ? "(ICU's)" : locale.c_str(),
               zone.empty() ? "(ICU's)" : zone.c_str());
}

} // namespace
} // namespace rnwebos::icu

using rnwebos::icu::resolve;
using rnwebos::icu::unsupported;

// <name> forwards to the TV's <name>_<major>; `fail` runs when its ICU has no such function
#define ICU_BRIDGE(ret, name, params, args, fail)                         \
  U_CAPI ret U_EXPORT2 name params {                                      \
    static const auto fn = resolve<ret(*) params>(#name);                 \
    if (!fn) { fail; }                                                    \
    return fn args;                                                       \
  }

// calendars and time zones
ICU_BRIDGE(int32_t, ucal_getDefaultTimeZone, (UChar* result, int32_t capacity, UErrorCode* status),
           (result, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(UEnumeration*, ucal_openTimeZones, (UErrorCode* status), (status), unsupported(status); return nullptr)

// collation
ICU_BRIDGE(UCollator*, ucol_open, (const char* loc, UErrorCode* status), (loc, status), unsupported(status); return nullptr)
ICU_BRIDGE(void, ucol_close, (UCollator* coll), (coll), return)
ICU_BRIDGE(UColAttributeValue, ucol_getAttribute, (const UCollator* coll, UColAttribute attr, UErrorCode* status),
           (coll, attr, status), unsupported(status); return UCOL_DEFAULT)
ICU_BRIDGE(void, ucol_setAttribute, (UCollator* coll, UColAttribute attr, UColAttributeValue value, UErrorCode* status),
           (coll, attr, value, status), unsupported(status); return)
ICU_BRIDGE(UCollationResult, ucol_strcoll,
           (const UCollator* coll, const UChar* source, int32_t sourceLength, const UChar* target, int32_t targetLength),
           (coll, source, sourceLength, target, targetLength), return UCOL_EQUAL)
ICU_BRIDGE(UEnumeration*, ucol_getKeywordValuesForLocale,
           (const char* key, const char* locale, UBool commonlyUsed, UErrorCode* status),
           (key, locale, commonlyUsed, status), unsupported(status); return nullptr)

// date formatting
ICU_BRIDGE(UDateFormat*, udat_open,
           (UDateFormatStyle timeStyle, UDateFormatStyle dateStyle, const char* locale, const UChar* tzID,
            int32_t tzIDLength, const UChar* pattern, int32_t patternLength, UErrorCode* status),
           (timeStyle, dateStyle, locale, tzID, tzIDLength, pattern, patternLength, status),
           unsupported(status); return nullptr)
ICU_BRIDGE(void, udat_close, (UDateFormat* format), (format), return)
ICU_BRIDGE(int32_t, udat_format,
           (const UDateFormat* format, UDate date, UChar* result, int32_t resultLength, UFieldPosition* position,
            UErrorCode* status),
           (format, date, result, resultLength, position, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, udat_toPattern,
           (const UDateFormat* fmt, UBool localized, UChar* result, int32_t resultLength, UErrorCode* status),
           (fmt, localized, result, resultLength, status), unsupported(status); return 0)
ICU_BRIDGE(UDateTimePatternGenerator*, udatpg_open, (const char* locale, UErrorCode* status), (locale, status),
           unsupported(status); return nullptr)
ICU_BRIDGE(void, udatpg_close, (UDateTimePatternGenerator* dtpg), (dtpg), return)
ICU_BRIDGE(int32_t, udatpg_getBestPatternWithOptions,
           (UDateTimePatternGenerator* dtpg, const UChar* skeleton, int32_t length, UDateTimePatternMatchOptions options,
            UChar* bestPattern, int32_t capacity, UErrorCode* status),
           (dtpg, skeleton, length, options, bestPattern, capacity, status), unsupported(status); return 0)

// enumerations
ICU_BRIDGE(void, uenum_close, (UEnumeration* en), (en), return)
ICU_BRIDGE(const UChar*, uenum_unext, (UEnumeration* en, int32_t* resultLength, UErrorCode* status),
           (en, resultLength, status), unsupported(status); return nullptr)
ICU_BRIDGE(UEnumeration*, uenum_openCharStringsEnumeration, (const char* const strings[], int32_t count, UErrorCode* status),
           (strings, count, status), unsupported(status); return nullptr)

// locales
ICU_BRIDGE(const char*, uloc_getDefault, (void), (), return "en_US")
ICU_BRIDGE(void, uloc_setDefault, (const char* localeID, UErrorCode* status), (localeID, status), unsupported(status); return)
ICU_BRIDGE(int32_t, uloc_countAvailable, (void), (), return 0)
ICU_BRIDGE(const char*, uloc_getAvailable, (int32_t n), (n), return nullptr)
ICU_BRIDGE(int32_t, uloc_forLanguageTag,
           (const char* langtag, char* localeID, int32_t localeIDCapacity, int32_t* parsedLength, UErrorCode* status),
           (langtag, localeID, localeIDCapacity, parsedLength, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, uloc_toLanguageTag,
           (const char* localeID, char* langtag, int32_t langtagCapacity, UBool strict, UErrorCode* status),
           (localeID, langtag, langtagCapacity, strict, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, uloc_acceptLanguage,
           (char* result, int32_t resultAvailable, UAcceptResult* outResult, const char** acceptList,
            int32_t acceptListCount, UEnumeration* availableLocales, UErrorCode* status),
           (result, resultAvailable, outResult, acceptList, acceptListCount, availableLocales, status),
           unsupported(status); return 0)

// date parts (ICU 57+: before that, formatToParts gives one literal)
ICU_BRIDGE(int32_t, udat_formatForFields,
           (const UDateFormat* format, UDate date, UChar* result, int32_t resultLength, UFieldPositionIterator* iterator,
            UErrorCode* status),
           (format, date, result, resultLength, iterator, status), unsupported(status); return 0)
ICU_BRIDGE(UFieldPositionIterator*, ufieldpositer_open, (UErrorCode* status), (status), unsupported(status); return nullptr)
ICU_BRIDGE(void, ufieldpositer_close, (UFieldPositionIterator* iterator), (iterator), return)
ICU_BRIDGE(int32_t, ufieldpositer_next, (UFieldPositionIterator* iterator, int32_t* beginIndex, int32_t* endIndex),
           (iterator, beginIndex, endIndex), return -1)

// case mapping by locale
ICU_BRIDGE(int32_t, u_strToUpper,
           (UChar* dest, int32_t destCapacity, const UChar* src, int32_t srcLength, const char* locale, UErrorCode* status),
           (dest, destCapacity, src, srcLength, locale, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, u_strToLower,
           (UChar* dest, int32_t destCapacity, const UChar* src, int32_t srcLength, const char* locale, UErrorCode* status),
           (dest, destCapacity, src, srcLength, locale, status), unsupported(status); return 0)

// plural rules (any ICU), relative time and lists (ICU 57+; list types and widths 67+)
ICU_BRIDGE(UPluralRules*, uplrules_openForType, (const char* locale, UPluralType type, UErrorCode* status),
           (locale, type, status), unsupported(status); return nullptr)
ICU_BRIDGE(int32_t, uplrules_select,
           (const UPluralRules* rules, double number, UChar* keyword, int32_t capacity, UErrorCode* status),
           (rules, number, keyword, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(URelativeDateTimeFormatter*, ureldatefmt_open,
           (const char* locale, UNumberFormat* nfToAdopt, UDateRelativeDateTimeFormatterStyle width,
            UDisplayContext capitalizationContext, UErrorCode* status),
           (locale, nfToAdopt, width, capitalizationContext, status), unsupported(status); return nullptr)
ICU_BRIDGE(int32_t, ureldatefmt_format,
           (const URelativeDateTimeFormatter* f, double offset, URelativeDateTimeUnit unit, UChar* result,
            int32_t capacity, UErrorCode* status),
           (f, offset, unit, result, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, ureldatefmt_formatNumeric,
           (const URelativeDateTimeFormatter* f, double offset, URelativeDateTimeUnit unit, UChar* result,
            int32_t capacity, UErrorCode* status),
           (f, offset, unit, result, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(UListFormatter*, ulistfmt_open, (const char* locale, UErrorCode* status), (locale, status),
           unsupported(status); return nullptr)
ICU_BRIDGE(UListFormatter*, ulistfmt_openForType,
           (const char* locale, UListFormatterType type, UListFormatterWidth width, UErrorCode* status),
           (locale, type, width, status), unsupported(status); return nullptr)
ICU_BRIDGE(void, ulistfmt_close, (UListFormatter* f), (f), return)
ICU_BRIDGE(int32_t, ulistfmt_format,
           (const UListFormatter* f, const UChar* const strings[], const int32_t* lengths, int32_t count,
            UChar* result, int32_t capacity, UErrorCode* status),
           (f, strings, lengths, count, result, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, uloc_addLikelySubtags, (const char* localeID, char* maximized, int32_t capacity, UErrorCode* status),
           (localeID, maximized, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(int32_t, uloc_minimizeSubtags, (const char* localeID, char* minimized, int32_t capacity, UErrorCode* status),
           (localeID, minimized, capacity, status), unsupported(status); return 0)

// version: the TV's (0.0 without ICU)
ICU_BRIDGE(void, u_getVersion, (UVersionInfo versionArray), (versionArray),
           std::memset(versionArray, 0, U_MAX_VERSION_LENGTH); return)

// number formatting: skeletons (ICU 62+), and the older formatters (any ICU)
ICU_BRIDGE(UNumberFormatter*, unumf_openForSkeletonAndLocale,
           (const UChar* skeleton, int32_t skeletonLen, const char* locale, UErrorCode* status),
           (skeleton, skeletonLen, locale, status), unsupported(status); return nullptr)
ICU_BRIDGE(UFormattedNumber*, unumf_openResult, (UErrorCode* status), (status), unsupported(status); return nullptr)
ICU_BRIDGE(void, unumf_formatDouble,
           (const UNumberFormatter* formatter, double value, UFormattedNumber* result, UErrorCode* status),
           (formatter, value, result, status), unsupported(status); return)
ICU_BRIDGE(int32_t, unumf_resultToString,
           (const UFormattedNumber* result, UChar* buffer, int32_t capacity, UErrorCode* status),
           (result, buffer, capacity, status), unsupported(status); return 0)
ICU_BRIDGE(UBool, unumf_resultNextFieldPosition,
           (const UFormattedNumber* result, UFieldPosition* position, UErrorCode* status),
           (result, position, status), unsupported(status); return false)
ICU_BRIDGE(void, unumf_close, (UNumberFormatter* formatter), (formatter), return)
ICU_BRIDGE(void, unumf_closeResult, (UFormattedNumber* result), (result), return)
ICU_BRIDGE(UNumberFormat*, unum_open,
           (UNumberFormatStyle style, const UChar* pattern, int32_t patternLength, const char* locale,
            UParseError* parseError, UErrorCode* status),
           (style, pattern, patternLength, locale, parseError, status), unsupported(status); return nullptr)
ICU_BRIDGE(void, unum_close, (UNumberFormat* fmt), (fmt), return)
ICU_BRIDGE(int32_t, unum_formatDouble,
           (const UNumberFormat* fmt, double number, UChar* result, int32_t resultLength, UFieldPosition* position,
            UErrorCode* status),
           (fmt, number, result, resultLength, position, status), unsupported(status); return 0)
ICU_BRIDGE(void, unum_setAttribute, (UNumberFormat* fmt, UNumberFormatAttribute attr, int32_t value),
           (fmt, attr, value), return)
ICU_BRIDGE(void, unum_setTextAttribute,
           (UNumberFormat* fmt, UNumberFormatTextAttribute tag, const UChar* value, int32_t length, UErrorCode* status),
           (fmt, tag, value, length, status), unsupported(status); return)
ICU_BRIDGE(int32_t, unum_getSymbol,
           (const UNumberFormat* fmt, UNumberFormatSymbol symbol, UChar* buffer, int32_t size, UErrorCode* status),
           (fmt, symbol, buffer, size, status), unsupported(status); return 0)
ICU_BRIDGE(UNumberingSystem*, unumsys_open, (const char* locale, UErrorCode* status), (locale, status),
           unsupported(status); return nullptr)
ICU_BRIDGE(const char*, unumsys_getName, (const UNumberingSystem* ns), (ns), return "latn")
ICU_BRIDGE(void, unumsys_close, (UNumberingSystem* ns), (ns), return)
ICU_BRIDGE(int32_t, ucurr_getDefaultFractionDigits, (const UChar* currency, UErrorCode* status), (currency, status),
           unsupported(status); return 2)

// ICU 65+; before that, the same list from uloc_getAvailable (ULOC_AVAILABLE_DEFAULT's)
ICU_BRIDGE(UEnumeration*, uloc_openAvailableByType, (ULocAvailableType type, UErrorCode* status), (type, status), {
  if (!status || U_FAILURE(*status)) return nullptr;
  static const std::vector<const char*> all = [] {
    std::vector<const char*> v;
    for (int32_t i = 0, n = uloc_countAvailable(); i < n; ++i) v.push_back(uloc_getAvailable(i));
    return v;
  }();
  return uenum_openCharStringsEnumeration(all.data(), int32_t(all.size()), status);
})

// ---- IDNA, for the WebView (platform/Idna.h); in every ICU since 4.6
#include "Idna.h"
#include "unicode/uidna.h"

int rnwebos::idnaToAscii(const char* in, size_t length, char* out, size_t outSize) {
  using Open = UIDNA* (*)(uint32_t, UErrorCode*);
  using ToAscii = int32_t (*)(const UIDNA*, const char*, int32_t, char*, int32_t, UIDNAInfo*, UErrorCode*);
  static const auto open = resolve<Open>("uidna_openUTS46");
  static const auto toAscii = resolve<ToAscii>("uidna_nameToASCII_UTF8");
  static UIDNA* idna = [] {
    if (!open) return static_cast<UIDNA*>(nullptr);
    UErrorCode status = U_ZERO_ERROR;
    // as browsers do (WHATWG URL: CheckBidi, CheckJoiners; nontransitional)
    UIDNA* u = open(UIDNA_CHECK_BIDI | UIDNA_CHECK_CONTEXTJ | UIDNA_NONTRANSITIONAL_TO_ASCII, &status);
    return U_SUCCESS(status) ? u : nullptr;
  }();
  if (!idna || !toAscii || length > 1024) return -1;
  UIDNAInfo info = UIDNA_INFO_INITIALIZER;
  UErrorCode status = U_ZERO_ERROR;
  const int32_t n = toAscii(idna, in, int32_t(length), out, int32_t(outSize), &info, &status);
  // a label too long, a hyphen at the ends and the like are allowed, as in browsers (beStrict false)
  const uint32_t fatal = info.errors & ~uint32_t(UIDNA_ERROR_EMPTY_LABEL | UIDNA_ERROR_LABEL_TOO_LONG |
                                                  UIDNA_ERROR_DOMAIN_NAME_TOO_LONG | UIDNA_ERROR_LEADING_HYPHEN |
                                                  UIDNA_ERROR_TRAILING_HYPHEN | UIDNA_ERROR_HYPHEN_3_4);
  if (U_FAILURE(status) || fatal != 0 || n < 0 || size_t(n) > outSize) return -1;
  return n;
}
