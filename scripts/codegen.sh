#!/usr/bin/env bash
# Generates RN's core codegen (FBReactNativeSpec: component props/events/descriptors, TurboModule specs)
# into build/codegen/out/jni, as ReactAndroid's generateCodegenArtifactsFromSchema does.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
RN=$ROOT/third_party/react-native/packages/react-native
T=$ROOT/tools/codegen
[ -d "$T/node_modules/@react-native/codegen" ] || (cd "$T" && npm install --ignore-scripts --no-audit --no-fund --legacy-peer-deps)
mkdir -p "$ROOT/build/codegen"
node "$T/node_modules/@react-native/codegen/lib/cli/combine/combine-js-to-schema-cli.js" --platform android "$ROOT/build/codegen/schema.json" "$RN/src"
node "$T/node_modules/react-native/scripts/generate-specs-cli.js" --platform android --schemaPath "$ROOT/build/codegen/schema.json" \
  --outputDir "$ROOT/build/codegen/out" --libraryName FBReactNativeSpec --javaPackageName com.facebook.fbreact.specs
