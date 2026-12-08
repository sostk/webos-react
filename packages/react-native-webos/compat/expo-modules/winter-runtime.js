// expo's winter runtime (expo/build/winter/runtime.native.js) on webOS: the same globals (URL,
// TextDecoderStream, structuredClone, ...) except fetch, which stays React Native's (the runtime's
// networking; expo/fetch is there for streamed responses).
// Swapped in by react-native-webos/metro.
import 'expo/build/winter/setupReactNativeEnvironment';
import './streams';
import {installFormDataPatch} from 'expo/build/winter/FormData';
import {installGlobal as install} from 'expo/build/winter/installGlobal';

install('TextDecoderStream', () => require('expo/build/winter/TextDecoderStream').TextDecoderStream);
install('TextEncoderStream', () => require('expo/build/winter/TextDecoderStream').TextEncoderStream);
install('URL', () => require('expo/build/winter/url').URL);
install('URLSearchParams', () => require('expo/build/winter/url').URLSearchParams);
install('DOMException', () => require('expo/build/winter/DOMException').DOMException);
install('__ExpoImportMetaRegistry', () => require('expo/build/winter/ImportMetaRegistry').ImportMetaRegistry);
install('structuredClone', () => require('@ungap/structured-clone').default);
installFormDataPatch(FormData);
Symbol.asyncIterator ??= Symbol.for('Symbol.asyncIterator');
