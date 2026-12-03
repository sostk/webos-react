// react-native-mmkv includes <MMKVCore/MMKV.h> and, except on Android, expects MMKV in namespace
// mmkv. MMKV's Linux build (as Android's) keeps it in the global namespace: alias it, as
// react-native-mmkv's MMKVTypes.hpp does for Android.
#pragma once
#include <MMKV.h> // third_party/mmkv/Core, on the include path after this directory

namespace mmkv {
using MMKV = ::MMKV;
using MMKVMode = ::MMKVMode;
using MMKVLogLevel = ::MMKVLogLevel;
constexpr auto MMKVLogDebug = ::MMKVLogDebug;
constexpr auto MMKVLogInfo = ::MMKVLogInfo;
constexpr auto MMKVLogWarning = ::MMKVLogWarning;
constexpr auto MMKVLogError = ::MMKVLogError;
constexpr auto MMKVLogNone = ::MMKVLogNone;
constexpr auto MMKV_SINGLE_PROCESS = ::MMKV_SINGLE_PROCESS;
constexpr auto MMKV_MULTI_PROCESS = ::MMKV_MULTI_PROCESS;
constexpr auto MMKV_READ_ONLY = ::MMKVMode::MMKV_READ_ONLY;
} // namespace mmkv
