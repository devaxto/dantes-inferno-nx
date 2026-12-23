#!/usr/bin/env bash
# Build the Quest probe APK. No game files. Needs the Android SDK, NDK 28.2 and a JDK.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
NDK="${ANDROID_NDK_ROOT:-$SDK/ndk/28.2.13676358}"
BUILD_TOOLS="${BUILD_TOOLS:-$SDK/build-tools/34.0.0}"
OUT="$ROOT/quest/out"
JOBS="${JOBS:-$(getconf _NPROCESSORS_ONLN)}"

[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "NDK not found at $NDK"; exit 1; }
[ -x "$BUILD_TOOLS/aapt" ] || { echo "build-tools not found at $BUILD_TOOLS"; exit 1; }

DEPS="$OUT/deps/openxr"
if [ ! -f "$DEPS/lib/libopenxr_loader.so" ]; then
  mkdir -p "$OUT/downloads" "$DEPS"
  AAR="$OUT/downloads/openxr_loader_for_android-1.1.65.aar"
  if [ ! -f "$AAR" ]; then
    curl -fsSL -o "$AAR" \
      https://repo1.maven.org/maven2/org/khronos/openxr/openxr_loader_for_android/1.1.65/openxr_loader_for_android-1.1.65.aar
  fi
  TMP="$(mktemp -d)"
  unzip -q "$AAR" 'prefab/modules/headers/include/*' 'jni/arm64-v8a/libopenxr_loader.so' -d "$TMP"
  rm -rf "$DEPS/include" "$DEPS/lib"
  mkdir -p "$DEPS/lib"
  mv "$TMP/prefab/modules/headers/include" "$DEPS/include"
  mv "$TMP/jni/arm64-v8a/libopenxr_loader.so" "$DEPS/lib/"
  rm -rf "$TMP"
fi

cmake -S "$ROOT/quest" -B "$OUT/probe" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release \
  -DDANTE_OPENXR_INCLUDE="$DEPS/include"
cmake --build "$OUT/probe" -j "$JOBS"

STAGE="$OUT/apk"
rm -rf "$STAGE"
mkdir -p "$STAGE/lib/arm64-v8a"
cp "$OUT/probe/libdantequest.so" "$STAGE/lib/arm64-v8a/"
cp "$DEPS/lib/libopenxr_loader.so" "$STAGE/lib/arm64-v8a/"
cp "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" \
  "$STAGE/lib/arm64-v8a/"

UNSIGNED="$OUT/dante-quest-probe-unsigned.apk"
"$BUILD_TOOLS/aapt" package -f -M "$ROOT/quest/android/AndroidManifest.xml" \
  -I "$SDK/platforms/android-34/android.jar" -F "$UNSIGNED"
(cd "$STAGE" && "$BUILD_TOOLS/aapt" add "$UNSIGNED" \
  lib/arm64-v8a/libdantequest.so \
  lib/arm64-v8a/libopenxr_loader.so \
  lib/arm64-v8a/libc++_shared.so)

ALIGNED="$OUT/dante-quest-probe-aligned.apk"
"$BUILD_TOOLS/zipalign" -f 4 "$UNSIGNED" "$ALIGNED"

KEY="$OUT/debug.keystore"
if [ ! -f "$KEY" ]; then
  keytool -genkeypair -keystore "$KEY" -storepass android -keypass android -alias androiddebugkey \
    -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Dante Quest Debug" >/dev/null
fi
APK="$OUT/dante-quest-probe.apk"
"$BUILD_TOOLS/apksigner" sign --ks "$KEY" --ks-pass pass:android --key-pass pass:android \
  --out "$APK" "$ALIGNED"
echo "$APK"
