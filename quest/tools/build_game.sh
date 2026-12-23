#!/usr/bin/env bash
# Build the Quest game APK.
#
# Hell's Gate 0.8.8 (Android preview) and ReXGlue v0.10.0 are fetched into quest/out and are not
# committed. Hell's Gate has no license file, so this repo does not vendor it.
#
#   quest/tools/build_game.sh
#   quest/tools/build_game.sh /path/to/game     # folder with default.xex and default.xexp
#
# Without a game folder the script still builds the headset status APK and the Android runtime.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
NDK="${ANDROID_NDK_ROOT:-$SDK/ndk/28.2.13676358}"
if [ -z "${BUILD_TOOLS:-}" ]; then
  if [ -x "$SDK/build-tools/35.0.0/d8" ]; then BUILD_TOOLS="$SDK/build-tools/35.0.0"
  else BUILD_TOOLS="$SDK/build-tools/34.0.0"
  fi
fi
OUT="$ROOT/quest/out"
SRC="$OUT/src"
JOBS="${JOBS:-2}"
HG_COMMIT="e273597d0c4a9fd07d6a2d49af21248521371aba"  # Hell's Gate 0.8.8-beta, the revision with Android
GAME="${1:-${DANTE_GAME:-}}"

[ -f "$NDK/build/cmake/android.toolchain.cmake" ] || { echo "NDK not found at $NDK"; exit 1; }
[ -x "$BUILD_TOOLS/aapt" ] || { echo "build-tools not found at $BUILD_TOOLS"; exit 1; }

mkdir -p "$SRC" "$OUT/downloads"

fetch_git() {
  local dir="$1" url="$2" rev="$3"
  if [ "$(git -C "$dir" rev-parse HEAD 2>/dev/null || true)" = "$rev" ]; then
    return
  fi
  rm -rf "$dir"
  mkdir -p "$dir"
  git -C "$dir" init -q
  git -C "$dir" remote add origin "$url"
  git -C "$dir" fetch -q --depth 1 origin "$rev"
  git -C "$dir" checkout -q FETCH_HEAD
}

echo "== Hell's Gate $HG_COMMIT"
if [ -d /tmp/hells-gate/.git ] && [ "$(git -C /tmp/hells-gate rev-parse HEAD)" = "$HG_COMMIT" ] && [ ! -d "$SRC/hells-gate/.git" ]; then
  cp -a /tmp/hells-gate "$SRC/hells-gate"
else
  fetch_git "$SRC/hells-gate" https://github.com/florinp93/hells-gate-recomp.git "$HG_COMMIT"
fi
HG="$SRC/hells-gate"

echo "== ReXGlue v0.10.0"
if [ ! -d "$SRC/rexglue-host/.git" ]; then
  if [ -d /tmp/rexglue/.git ]; then
    cp -a /tmp/rexglue "$SRC/rexglue-host"
  else
    git clone -q --branch v0.10.0 --depth 1 https://github.com/rexglue/rexglue-sdk.git "$SRC/rexglue-host"
    git -C "$SRC/rexglue-host" submodule update --init --recursive --depth 1 -j 4
  fi
fi

reset_sdk() {
  git -C "$1" checkout -q -- .
  git -C "$1" clean -fdq -e out
}

reset_sdk "$SRC/rexglue-host"
git -C "$SRC/rexglue-host" apply "$HG/patches/sdk/rexglue-sdk-v0.10.0.patch"

# Keep the Android object files. The sources are refreshed from the host tree on every run.
ANDROID_OUT=""
if [ -d "$SRC/rexglue-android/out" ]; then
  ANDROID_OUT="$SRC/rexglue-android-out"
  rm -rf "$ANDROID_OUT"
  mv "$SRC/rexglue-android/out" "$ANDROID_OUT"
fi
rm -rf "$SRC/rexglue-android"
cp -a "$SRC/rexglue-host" "$SRC/rexglue-android"
rm -rf "$SRC/rexglue-android/out"
if [ -n "$ANDROID_OUT" ]; then
  mv "$ANDROID_OUT" "$SRC/rexglue-android/out"
fi
git -C "$SRC/rexglue-android" apply "$HG/patches/sdk/rexglue-sdk-android.patch"
python3 "$ROOT/quest/tools/patch_runtime.py" "$SRC/rexglue-android"

HOST_CLI="$SRC/rexglue-host/out/linux-amd64/rexglue"
if [ ! -x "$HOST_CLI" ]; then
  echo "== host rexglue"
  cmake -S "$SRC/rexglue-host" -B "$SRC/rexglue-host/out/host" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-20 -DCMAKE_CXX_COMPILER=clang++-20 \
    -DCMAKE_CXX_FLAGS=-mssse3 -DREXGLUE_USE_VULKAN=ON -DREXGLUE_ENABLE_TRACY=OFF
  cmake --build "$SRC/rexglue-host/out/host" --target rexglue -j "$JOBS"
fi

echo "== Quest runtime library"
DEPS="$OUT/deps/openxr"
if [ ! -f "$DEPS/lib/libopenxr_loader.so" ]; then
  "$ROOT/quest/tools/build_probe.sh" >/dev/null
fi
cmake -S "$ROOT/quest" -B "$OUT/game-native" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release -DDANTE_OPENXR_INCLUDE="$DEPS/include" -DDANTE_QUEST_GAME=ON
cmake --build "$OUT/game-native" --target dantequestgame -j "$JOBS"

echo "== Android runtime"
ANDROID_SDK_BUILD="$OUT/android-sdk"
cmake -S "$SRC/rexglue-android" -B "$ANDROID_SDK_BUILD" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_USE_VULKAN=ON \
  -DREXGLUE_HOST_CLI="$HOST_CLI"
cmake --build "$ANDROID_SDK_BUILD" --target rexruntime rexgpu-xenos SDL3-shared -j "$JOBS"

if [ -z "$GAME" ]; then
  for candidate in "$ROOT/quest/game" "$ROOT/game" "$ROOT/rom"; do
    if [ -f "$candidate/default.xex" ]; then GAME="$candidate"; break; fi
  done
fi

NATIVE="$OUT/game-libs/arm64-v8a"
rm -rf "$OUT/game-libs"
mkdir -p "$NATIVE"
cp "$OUT/game-native/libdantequest.so" "$NATIVE/"
cp "$DEPS/lib/libopenxr_loader.so" "$NATIVE/"
cp "$NDK/toolchains/llvm/prebuilt/linux-x86_64/sysroot/usr/lib/aarch64-linux-android/libc++_shared.so" "$NATIVE/"

pack_apk() {
  local apk_name="$1"
  local stage="$OUT/game-apk"
  rm -rf "$stage"
  mkdir -p "$stage/lib/arm64-v8a" "$stage/classes"
  cp "$NATIVE/"*.so "$stage/lib/arm64-v8a/"
  local sdl_java="$SRC/rexglue-android/thirdparty/sdl3/android-project/app/src/main/java"
  mapfile -t java_files < <(find "$sdl_java" "$ROOT/quest/android/game/java" -name '*.java' | sort)
  javac -g:none --release 11 -classpath "$SDK/platforms/android-34/android.jar" -d "$stage/classes" "${java_files[@]}"
  jar cf "$stage/classes.jar" -C "$stage/classes" .
  "$BUILD_TOOLS/d8" --min-api 29 --lib "$SDK/platforms/android-34/android.jar" --output "$stage" "$stage/classes.jar"
  [ -f "$stage/classes.dex" ] || { echo "d8 did not write classes.dex. Use Android build-tools 35."; exit 1; }
  local unsigned="$OUT/${apk_name}-unsigned.apk"
  "$BUILD_TOOLS/aapt" package -f -M "$ROOT/quest/android/game/AndroidManifest.xml" \
    -I "$SDK/platforms/android-34/android.jar" -F "$unsigned"
  (
    cd "$stage"
    "$BUILD_TOOLS/aapt" add "$unsigned" classes.dex
    for lib in lib/arm64-v8a/*.so; do
      "$BUILD_TOOLS/aapt" add "$unsigned" "$lib"
    done
  )
  local aligned="$OUT/${apk_name}-aligned.apk"
  "$BUILD_TOOLS/zipalign" -f 4 "$unsigned" "$aligned"
  local key="$OUT/debug.keystore"
  if [ ! -f "$key" ]; then
    keytool -genkeypair -keystore "$key" -storepass android -keypass android -alias androiddebugkey \
      -keyalg RSA -keysize 2048 -validity 10000 -dname "CN=Dante Quest Debug" >/dev/null
  fi
  "$BUILD_TOOLS/apksigner" sign --ks "$key" --ks-pass pass:android --key-pass pass:android \
    --out "$OUT/${apk_name}.apk" "$aligned"
  echo "$OUT/${apk_name}.apk"
}

if [ -z "$GAME" ] || [ ! -f "$GAME/default.xex" ]; then
  echo "Game files are not here yet. Status APK:"
  pack_apk dante-quest
  echo "Copy default.xex, default.xexp and the disc files to the headset, then rerun with that folder."
  exit 0
fi

echo "== codegen from $GAME"
GAME="$(cd "$GAME" && pwd)"
WORK="$HG"
mkdir -p "$WORK/game"
cp "$GAME/default.xex" "$WORK/game/default.xex"
if [ -f "$GAME/default.xexp" ]; then
  cp "$GAME/default.xexp" "$WORK/game/default.xexp"
fi
# The Android tree must see the same patched SDK the game links.
rm -rf "$WORK/thirdparty/rexglue-sdk"
ln -s "$SRC/rexglue-android" "$WORK/thirdparty/rexglue-sdk"
(
  cd "$WORK"
  "$HOST_CLI" init --force --project-name dantes_inferno --project-root . \
    --xex-path game/default.xex --game-root game
  if [ -f dantes_inferno_manifest.toml.back ]; then
    cp dantes_inferno_manifest.toml.back dantes_inferno_manifest.toml
  fi
  "$HOST_CLI" --force codegen dantes_inferno_manifest.toml
  python3 patches/generated/apply_generated_patches.py
  python3 patches/generated/drop_out_of_range_mappings.py
)

echo "== Android game"
cmake -S "$HG" -B "$OUT/android-game" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_shared \
  -DCMAKE_BUILD_TYPE=Release -DDANTESINFERNO_NATIVE_RENDERER=OFF \
  -DDANTESINFERNO_BUILD_LAUNCHER=OFF -DDANTESINFERNO_FIDELITYFX=OFF \
  -DREXGLUE_ENABLE_TRACY=OFF -DREXSDK_DIR="$SRC/rexglue-android" \
  -DREXGLUE_HOST_CLI="$HOST_CLI"
cmake --build "$OUT/android-game" --target dantes_inferno rexgpu-xenos main_hook file_redirect_hook hook_impl -j "$JOBS"

cp "$OUT/android-game/libmain.so" "$NATIVE/" 2>/dev/null || find "$OUT/android-game" -name 'libmain.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'librexruntime.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'librexgpu-xenos.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'libSDL3.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'libmain_hook.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'libfile_redirect_hook.so' -exec cp {} "$NATIVE/" \;
find "$OUT/android-game" -name 'libhook_impl.so' -exec cp {} "$NATIVE/" \;
"$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin/aarch64-linux-android29-clang" -shared -fPIC -O1 \
  -o "$NATIVE/libcrashlog.so" "$HG/android/crashlog/crashlog.c" -llog -ldl

pack_apk dante-quest
echo "Install with: adb install -r $OUT/dante-quest.apk"
echo "Then copy the game folder to Android/data/com.devaxto.dantequest/files/game/"
