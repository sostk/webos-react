// react-native-localize for webOS: the same API (v3), answered from the TV's settings (menu and
// format languages, country, clock, time zone: react-native-webos's PlatformConstants) and small
// tables, as Hermes has no Intl here. Swapped in for 'react-native-localize' by
// react-native-webos/metro when bundling for webOS.
import React from 'react';
import {Platform} from 'react-native';
import {Luna} from '../luna';

const C = Platform.constants ?? {};

// ISO 3166-1 alpha-3 -> alpha-2 (the TV keeps its country as "AUS"), from iso-codes
const A3 = 'ABWAWAFGAFAGOAOAIAAIALAAXALBALANDADAREAEARGARARMAMASMASATAAQATFTFATGAGAUSAUAUTATAZEAZBDIBIBELBEBENBJBESBQBFABFBGDBDBGRBGBHRBHBHSBSBIHBABLMBLBLRBYBLZBZBMUBMBOLBOBRABRBRBBBBRNBNBTNBTBVTBVBWABWCAFCFCANCACCKCCCHECHCHLCLCHNCNCIVCICMRCMCODCDCOGCGCOKCKCOLCOCOMKMCPVCVCRICRCUBCUCUWCWCXRCXCYMKYCYPCYCZECZDEUDEDJIDJDMADMDNKDKDOMDODZADZECUECEGYEGERIERESHEHESPESESTEEETHETFINFIFJIFJFLKFKFRAFRFROFOFSMFMGABGAGBRGBGEOGEGGYGGGHAGHGIBGIGINGNGLPGPGMBGMGNBGWGNQGQGRCGRGRDGDGRLGLGTMGTGUFGFGUMGUGUYGYHKGHKHMDHMHNDHNHRVHRHTIHTHUNHUIDNIDIMNIMINDINIOTIOIRLIEIRNIRIRQIQISLISISRILITAITJAMJMJEYJEJORJOJPNJPKAZKZKENKEKGZKGKHMKHKIRKIKNAKNKORKRKWTKWLAOLALBNLBLBRLRLBYLYLCALCLIELILKALKLSOLSLTULTLUXLULVALVMACMOMAFMFMARMAMCOMCMDAMDMDGMGMDVMVMEXMXMHLMHMKDMKMLIMLMLTMTMMRMMMNEMEMNGMNMNPMPMOZMZMRTMRMSRMSMTQMQMUSMUMWIMWMYSMYMYTYTNAMNANCLNCNERNENFKNFNGANGNICNINIUNUNLDNLNORNONPLNPNRUNRNZLNZOMNOMPAKPKPANPAPCNPNPERPEPHLPHPLWPWPNGPGPOLPLPRIPRPRKKPPRTPTPRYPYPSEPSPYFPFQATQAREUREROURORUSRURWARWSAUSASDNSDSENSNSGPSGSGSGSSHNSHSJMSJSLBSBSLESLSLVSVSMRSMSOMSOSPMPMSRBRSSSDSSSTPSTSURSRSVKSKSVNSISWESESWZSZSXMSXSYCSCSYRSYTCATCTCDTDTGOTGTHATHTJKTJTKLTKTKMTMTLSTLTONTOTTOTTTUNTNTURTRTUVTVTWNTWTZATZUGAUGUKRUAUMIUMURYUYUSAUSUZBUZVATVAVCTVCVENVEVGBVGVIRVIVNMVNVUTVUWLFWFWSMWSYEMYEZAFZAZMBZMZWEZW';
function alpha2(code) {
  if (!code) return '';
  if (code.length === 2) return code.toUpperCase();
  for (let i = 0; i < A3.length; i += 5) if (A3.startsWith(code.toUpperCase(), i)) return A3.slice(i + 3, i + 5);
  return '';
}

const RTL = new Set(['ar', 'he', 'iw', 'fa', 'ur', 'yi', 'ps', 'sd', 'dv', 'ug', 'ckb']);
function parse(tag) {
  const parts = (tag || 'en-US').replace(/_/g, '-').split('-');
  const languageCode = parts[0].toLowerCase();
  const scriptCode = parts.find((p, i) => i > 0 && p.length === 4);
  const region = parts.find((p, i) => i > 0 && (p.length === 2 || /^\d{3}$/.test(p)));
  return {languageCode, scriptCode, region: region?.toUpperCase()};
}

const country = alpha2(C.country) || parse(C.locale).region || 'US';

function locale(tag) {
  const {languageCode, scriptCode, region} = parse(tag);
  const countryCode = region || country;
  const languageTag = [languageCode, scriptCode, countryCode].filter(Boolean).join('-');
  return Object.freeze({languageCode, ...(scriptCode ? {scriptCode} : {}), countryCode, languageTag, isRTL: RTL.has(languageCode)});
}

// the menu language first, then the format language if it differs
const LOCALES = Object.freeze([...new Set([C.locale, C.formatLocale].filter(Boolean))].map(locale).concat(
  C.locale || C.formatLocale ? [] : [locale('en-US')]));

// decimal / grouping separators by language (CLDR's common cases)
const COMMA_DECIMAL = new Set(['de', 'fr', 'es', 'it', 'pt', 'nl', 'ru', 'pl', 'tr', 'sv', 'da', 'fi', 'nb', 'no', 'nn',
  'cs', 'sk', 'sl', 'hr', 'sr', 'bs', 'hu', 'ro', 'bg', 'el', 'uk', 'be', 'lt', 'lv', 'et', 'id', 'vi', 'ca', 'gl', 'eu',
  'is', 'kk', 'az', 'ka', 'hy', 'mk', 'sq', 'af', 'mn', 'uz']);
const SPACE_GROUPING = new Set(['fr', 'ru', 'pl', 'sv', 'fi', 'nb', 'no', 'nn', 'cs', 'sk', 'hu', 'bg', 'uk', 'be', 'lt',
  'lv', 'et', 'kk', 'af', 'uz', 'hy', 'ka', 'az']);
function numberFormat(tag) {
  const {languageCode, region} = parse(tag);
  if (languageCode === 'de' && (region === 'CH' || region === 'LI')) return {decimalSeparator: '.', groupingSeparator: '’'};
  if (languageCode === 'pt' && region !== 'BR') return {decimalSeparator: ',', groupingSeparator: ' '};
  if (!COMMA_DECIMAL.has(languageCode)) return {decimalSeparator: '.', groupingSeparator: ','};
  return {decimalSeparator: ',', groupingSeparator: SPACE_GROUPING.has(languageCode) ? ' ' : '.'};
}

// country -> currency (ISO 4217); the euro area below
const EURO = 'AT BE HR CY EE FI FR DE GR IE IT LV LT LU MT NL PT SK SI ES AD MC SM VA ME XK';
const CURRENCY = {US: 'USD', GB: 'GBP', AU: 'AUD', NZ: 'NZD', CA: 'CAD', JP: 'JPY', KR: 'KRW', CN: 'CNY', TW: 'TWD',
  HK: 'HKD', SG: 'SGD', IN: 'INR', ID: 'IDR', MY: 'MYR', TH: 'THB', VN: 'VND', PH: 'PHP', BR: 'BRL', MX: 'MXN', AR: 'ARS',
  CL: 'CLP', CO: 'COP', PE: 'PEN', ZA: 'ZAR', NG: 'NGN', KE: 'KES', EG: 'EGP', SA: 'SAR', AE: 'AED', IL: 'ILS', TR: 'TRY',
  RU: 'RUB', UA: 'UAH', PL: 'PLN', CZ: 'CZK', HU: 'HUF', RO: 'RON', BG: 'BGN', SE: 'SEK', NO: 'NOK', DK: 'DKK', IS: 'ISK',
  CH: 'CHF', LI: 'CHF', RS: 'RSD', BA: 'BAM', MK: 'MKD', AL: 'ALL', KZ: 'KZT', PK: 'PKR', BD: 'BDT', LK: 'LKR', NP: 'NPR',
  IR: 'IRR', IQ: 'IQD', JO: 'JOD', KW: 'KWD', QA: 'QAR', OM: 'OMR', BH: 'BHD', MA: 'MAD', DZ: 'DZD', TN: 'TND'};
for (const c of EURO.split(' ')) CURRENCY[c] = 'EUR';

const FAHRENHEIT = new Set(['US', 'BS', 'BZ', 'KY', 'PW', 'LR', 'FM', 'MH', 'PR', 'GU', 'VI', 'AS', 'MP']);
const IMPERIAL = new Set(['US', 'LR', 'MM']);
// countries whose usual clock is 12-hour
const TWELVE_HOUR = new Set(['US', 'CA', 'AU', 'NZ', 'IN', 'PH', 'PK', 'BD', 'EG', 'SA', 'MY', 'KR', 'TW', 'CO', 'MX',
  'SV', 'HN', 'NI', 'JO']);

export const getCalendar = () => 'gregorian';
export const getCountry = () => country;
export const getCurrencies = () => [...new Set(LOCALES.map(l => CURRENCY[l.countryCode]).concat(CURRENCY[country]).filter(Boolean))];
export const getLocales = () => LOCALES;
export const getNumberFormatSettings = () => numberFormat(C.formatLocale || C.locale);
export const getTemperatureUnit = () => (FAHRENHEIT.has(country) ? 'fahrenheit' : 'celsius');
export const getTimeZone = () => C.timeZone || 'UTC';
export const uses24HourClock = () => (C.clock === '24' ? true : C.clock === '12' ? false : !TWELVE_HOUR.has(country));
export const usesMetricSystem = () => !IMPERIAL.has(country);
export const usesAutoDateAndTime = () => undefined;
export const usesAutoTimeZone = () => undefined;

// as the library: an exact tag first, then a tag of the same language
export function findBestLanguageTag(languageTags) {
  for (const l of LOCALES) {
    const exact = languageTags.find(t => t.toLowerCase() === l.languageTag.toLowerCase());
    if (exact) return {languageTag: exact, isRTL: l.isRTL};
    const sameLanguage = languageTags.find(t => parse(t).languageCode === l.languageCode && !parse(t).region)
      ?? languageTags.find(t => parse(t).languageCode === l.languageCode);
    if (sameLanguage) return {languageTag: sameLanguage, isRTL: l.isRTL};
  }
  return undefined;
}

// the TV's language settings (no per-app language on webOS)
export const openAppLanguageSettings = () =>
  Luna.call('luna://com.webos.applicationManager/launch', {id: 'com.palm.app.settings', params: {target: 'language'}}).then(() => undefined);

const api = {getCalendar, getCountry, getCurrencies, getLocales, getNumberFormatSettings, getTemperatureUnit, getTimeZone,
  uses24HourClock, usesMetricSystem, usesAutoDateAndTime, usesAutoTimeZone, findBestLanguageTag, openAppLanguageSettings};
export const useLocalize = () => api;
export const ServerLanguagesProvider = ({children}) => React.createElement(React.Fragment, null, children);
