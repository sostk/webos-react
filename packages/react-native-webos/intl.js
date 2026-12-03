// The Intl constructors Hermes doesn't have: PluralRules, RelativeTimeFormat, ListFormat and Locale.
// Their locale data is the TV's own ICU (the runtime's WebOSIntl module, through its ICU bridge),
// so the results match the TV's CLDR version, as Intl.NumberFormat and DateTimeFormat do.
// Installed by setUpGlobals (Libraries/Core/setUpGlobals.webos.js) where Intl lacks them.
//
// ICU before 57 (webOS 1-3) has no relative time or list formatting, and before 67 (webOS 1-23)
// lists are 'conjunction' / 'long' only: those cases fall back to English.
'use strict';

let native;
function Native() {
  native ??= require('react-native/Libraries/TurboModule/TurboModuleRegistry').get('WebOSIntl');
  return native;
}

const option = (options, name, values, fallback) => {
  const v = options?.[name];
  if (v === undefined) return fallback;
  const s = String(v);
  if (values && !values.includes(s)) throw new RangeError(`Value ${s} out of range for ${name}`);
  return s;
};

// the locale Intl would resolve for these locales (Hermes's own resolution, through NumberFormat)
const resolveLocale = locales => new Intl.NumberFormat(locales).resolvedOptions().locale;
const supportedLocalesOf = (locales, options) => Intl.NumberFormat.supportedLocalesOf(locales, options);

function define(name, value) {
  Object.defineProperty(value.prototype, Symbol.toStringTag, {value: `Intl.${name}`, configurable: true});
  Object.defineProperty(Intl, name, {value, writable: true, configurable: true, enumerable: false});
}

// --- PluralRules ---
const PROBES = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 19, 20, 21, 22, 23, 100, 101, 102, 103, 1000000,
  0.5, 1.5, 2.5, 0.1, 1.1, 2.1];
const CATEGORY_ORDER = ['zero', 'one', 'two', 'few', 'many', 'other'];

class PluralRules {
  #locale; #type; #digits; #rounder;
  constructor(locales, options) {
    if (new.target === undefined) throw new TypeError("Constructor Intl.PluralRules requires 'new'");
    this.#locale = resolveLocale(locales);
    this.#type = option(options, 'type', ['cardinal', 'ordinal'], 'cardinal');
    // the digit options round the number the way NumberFormat would
    this.#rounder = new Intl.NumberFormat('en', {
      useGrouping: false,
      minimumIntegerDigits: options?.minimumIntegerDigits,
      minimumFractionDigits: options?.minimumFractionDigits,
      maximumFractionDigits: options?.maximumFractionDigits,
      minimumSignificantDigits: options?.minimumSignificantDigits,
      maximumSignificantDigits: options?.maximumSignificantDigits,
    });
    this.#digits = this.#rounder.resolvedOptions();
  }
  select(n) {
    const x = Number(n);
    if (!Number.isFinite(x)) return 'other';
    const rounded = Number(this.#rounder.format(Math.abs(x)));
    return Native()?.pluralSelect(this.#locale, this.#type, rounded) ?? (rounded === 1 ? 'one' : 'other');
  }
  selectRange(start, end) {
    if (start === undefined || end === undefined) throw new TypeError('start and end are required');
    return this.select(end);
  }
  resolvedOptions() {
    const seen = new Set(PROBES.map(p => this.select(p)));
    const d = this.#digits;
    const o = {locale: this.#locale, type: this.#type, minimumIntegerDigits: d.minimumIntegerDigits};
    if (d.minimumSignificantDigits !== undefined) {
      o.minimumSignificantDigits = d.minimumSignificantDigits;
      o.maximumSignificantDigits = d.maximumSignificantDigits;
    } else {
      o.minimumFractionDigits = d.minimumFractionDigits;
      o.maximumFractionDigits = d.maximumFractionDigits;
    }
    o.pluralCategories = CATEGORY_ORDER.filter(c => seen.has(c));
    return o;
  }
  static supportedLocalesOf(locales, options) { return supportedLocalesOf(locales, options); }
}

// --- RelativeTimeFormat ---
const UNITS = ['year', 'quarter', 'month', 'week', 'day', 'hour', 'minute', 'second'];
function singularUnit(unit) {
  const u = String(unit);
  const s = u.endsWith('s') ? u.slice(0, -1) : u;
  if (!UNITS.includes(s)) throw new RangeError(`Invalid unit argument for format() '${u}'`);
  return s;
}
// ICU < 57: English
function englishRelative(value, unit, numeric) {
  if (numeric === 'auto') {
    const words = {day: ['yesterday', 'today', 'tomorrow'], year: ['last year', 'this year', 'next year'],
      month: ['last month', 'this month', 'next month'], week: ['last week', 'this week', 'next week'],
      quarter: ['last quarter', 'this quarter', 'next quarter']}[unit];
    if (words && (value === -1 || value === 0 || value === 1) && !Object.is(value, -0)) return words[value + 1];
    if (value === 0 && ['hour', 'minute', 'second'].includes(unit)) return unit === 'second' ? 'now' : `this ${unit}`;
  }
  const abs = Math.abs(value);
  const n = new Intl.NumberFormat('en').format(abs);
  const u = abs === 1 ? unit : `${unit}s`;
  return value < 0 || Object.is(value, -0) ? `${n} ${u} ago` : `in ${n} ${u}`;
}

class RelativeTimeFormat {
  #locale; #style; #numeric; #numberingSystem;
  constructor(locales, options) {
    if (new.target === undefined) throw new TypeError("Constructor Intl.RelativeTimeFormat requires 'new'");
    option(options, 'localeMatcher', ['lookup', 'best fit'], 'best fit');
    const nf = new Intl.NumberFormat(locales, options?.numberingSystem ? {numberingSystem: options.numberingSystem} : undefined);
    const r = nf.resolvedOptions();
    this.#locale = r.locale;
    this.#numberingSystem = r.numberingSystem;
    this.#style = option(options, 'style', ['long', 'short', 'narrow'], 'long');
    this.#numeric = option(options, 'numeric', ['always', 'auto'], 'always');
  }
  format(value, unit) {
    const v = Number(value);
    if (!Number.isFinite(v)) throw new RangeError('Invalid number value');
    const u = singularUnit(unit);
    return Native()?.relativeTime(this.#locale, this.#style, this.#numeric, v, u) ?? englishRelative(v, u, this.#numeric);
  }
  formatToParts(value, unit) {
    const v = Number(value);
    const u = singularUnit(unit);
    const s = this.format(v, u);
    const nf = new Intl.NumberFormat(this.#locale);
    const number = nf.format(Math.abs(v));
    const at = s.indexOf(number);
    if (at < 0) return [{type: 'literal', value: s}];
    const parts = [];
    if (at > 0) parts.push({type: 'literal', value: s.slice(0, at)});
    for (const p of nf.formatToParts(Math.abs(v))) parts.push({...p, unit: u});
    if (at + number.length < s.length) parts.push({type: 'literal', value: s.slice(at + number.length)});
    return parts;
  }
  resolvedOptions() {
    return {locale: this.#locale, style: this.#style, numeric: this.#numeric, numberingSystem: this.#numberingSystem};
  }
  static supportedLocalesOf(locales, options) { return supportedLocalesOf(locales, options); }
}

// --- ListFormat ---
function englishList(items, type, style) {
  if (items.length === 0) return '';
  if (items.length === 1) return items[0];
  const word = type === 'disjunction' ? 'or' : type === 'unit' ? '' : style === 'long' ? 'and' : style === 'short' ? '&' : '';
  const sep = type === 'unit' && style === 'narrow' ? ' ' : ', ';
  if (items.length === 2) return word ? `${items[0]} ${word} ${items[1]}` : `${items[0]}${sep}${items[1]}`;
  const head = items.slice(0, -1).join(sep);
  return word ? `${head}, ${word} ${items[items.length - 1]}` : `${head}${sep}${items[items.length - 1]}`;
}

class ListFormat {
  #locale; #type; #style;
  constructor(locales, options) {
    if (new.target === undefined) throw new TypeError("Constructor Intl.ListFormat requires 'new'");
    option(options, 'localeMatcher', ['lookup', 'best fit'], 'best fit');
    this.#locale = resolveLocale(locales);
    this.#type = option(options, 'type', ['conjunction', 'disjunction', 'unit'], 'conjunction');
    this.#style = option(options, 'style', ['long', 'short', 'narrow'], 'long');
  }
  #items(list) {
    if (list === undefined) return [];
    const items = [];
    for (const item of list) {
      if (typeof item !== 'string') throw new TypeError(`Iterable yielded ${String(item)} which is not a string`);
      items.push(item);
    }
    return items;
  }
  format(list) {
    const items = this.#items(list);
    if (items.length === 0) return '';
    return Native()?.listFormat(this.#locale, this.#type, this.#style, items) ?? englishList(items, this.#type, this.#style);
  }
  formatToParts(list) {
    const items = this.#items(list);
    const s = this.format(items);
    const parts = [];
    let at = 0;
    for (const item of items) {
      const i = s.indexOf(item, at);
      if (i < 0) return [{type: 'literal', value: s}];
      if (i > at) parts.push({type: 'literal', value: s.slice(at, i)});
      parts.push({type: 'element', value: item});
      at = i + item.length;
    }
    if (at < s.length) parts.push({type: 'literal', value: s.slice(at)});
    return parts;
  }
  resolvedOptions() {
    return {locale: this.#locale, type: this.#type, style: this.#style};
  }
  static supportedLocalesOf(locales, options) { return supportedLocalesOf(locales, options); }
}

// --- Locale ---
const KEYS = {calendar: 'ca', collation: 'co', hourCycle: 'hc', caseFirst: 'kf', numeric: 'kn', numberingSystem: 'nu'};

class Locale {
  #tag;
  constructor(tag, options) {
    if (new.target === undefined) throw new TypeError("Constructor Intl.Locale requires 'new'");
    if (typeof tag !== 'string' && !(tag instanceof Locale)) throw new TypeError('First argument to Intl.Locale must be a string or Locale');
    // Hermes's getCanonicalLocales drops -u- extensions: canonicalize the base name only
    let [base, ext = ''] = String(tag).split(/-u-/i);
    base = Intl.getCanonicalLocales(base)[0];
    ext = ext.toLowerCase();
    let [language, ...rest] = base.split('-');
    let script = rest.find(p => p.length === 4);
    let region = rest.find(p => p.length === 2 || /^\d{3}$/.test(p));
    const variants = rest.filter(p => p !== script && p !== region);
    if (options?.language !== undefined) language = String(options.language);
    if (options?.script !== undefined) script = String(options.script);
    if (options?.region !== undefined) region = String(options.region);
    // -u- keywords: key value pairs
    const keywords = new Map();
    const tokens = ext ? ext.split('-') : [];
    for (let i = 0; i < tokens.length; i++) {
      if (tokens[i].length === 2) {
        const key = tokens[i];
        const values = [];
        while (i + 1 < tokens.length && tokens[i + 1].length > 2) values.push(tokens[++i]);
        keywords.set(key, values.join('-') || 'true');
      }
    }
    for (const [name, key] of Object.entries(KEYS)) {
      if (options?.[name] !== undefined) keywords.set(key, name === 'numeric' ? String(Boolean(options[name])) : String(options[name]));
    }
    const baseName = [language, script, region, ...variants].filter(Boolean).join('-');
    const u = [...keywords].sort(([a], [b]) => (a < b ? -1 : 1))
      .map(([k, v]) => (v === 'true' ? k : `${k}-${v}`)).join('-');
    this.#tag = u ? `${Intl.getCanonicalLocales(baseName)[0]}-u-${u}` : Intl.getCanonicalLocales(baseName)[0];
  }
  #parts() {
    const [base, ext = ''] = this.#tag.split(/-u-/);
    const [language, ...rest] = base.split('-');
    const keywords = {};
    const tokens = ext ? ext.split('-') : [];
    for (let i = 0; i < tokens.length; i++) {
      if (tokens[i].length === 2) {
        const key = tokens[i];
        const values = [];
        while (i + 1 < tokens.length && tokens[i + 1].length > 2) values.push(tokens[++i]);
        keywords[key] = values.join('-') || 'true';
      }
    }
    return {base, language, script: rest.find(p => p.length === 4), region: rest.find(p => p.length === 2 || /^\d{3}$/.test(p)), keywords};
  }
  get baseName() { return this.#parts().base; }
  get language() { return this.#parts().language; }
  get script() { return this.#parts().script; }
  get region() { return this.#parts().region; }
  get calendar() { return this.#parts().keywords.ca; }
  get collation() { return this.#parts().keywords.co; }
  get hourCycle() { return this.#parts().keywords.hc; }
  get caseFirst() { return this.#parts().keywords.kf; }
  get numeric() { return this.#parts().keywords.kn === 'true'; }
  get numberingSystem() { return this.#parts().keywords.nu; }
  #withBase(base) {
    const ext = this.#tag.split(/-u-/)[1];
    return new Locale(ext ? `${base}-u-${ext}` : base);
  }
  maximize() { return this.#withBase(Native()?.likelySubtags(this.baseName, true) ?? this.baseName); }
  minimize() { return this.#withBase(Native()?.likelySubtags(this.baseName, false) ?? this.baseName); }
  toString() { return this.#tag; }
  toJSON() { return this.#tag; }
}

function install() {
  if (typeof Intl === 'undefined') return;
  if (!Intl.PluralRules) define('PluralRules', PluralRules);
  if (!Intl.RelativeTimeFormat) define('RelativeTimeFormat', RelativeTimeFormat);
  if (!Intl.ListFormat) define('ListFormat', ListFormat);
  if (!Intl.Locale) define('Locale', Locale);
}

module.exports = {install, PluralRules, RelativeTimeFormat, ListFormat, Locale};
