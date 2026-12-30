#!/usr/bin/env bash
# Сборка APK LiaDown без Gradle: NDK clang++ → aapt2 → zip → zipalign → apksigner.
#   ./build_apk.sh            — собрать build/LiaDown.apk (arm64-v8a + x86_64)
#   ABIS="arm64-v8a" ./build_apk.sh — только под ARM
# Требуется Android SDK (platforms/android-35, build-tools 36, NDK r28+), java/keytool.
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
if [ -n "${ANDROID_NDK_HOME:-}" ] && [ -d "$ANDROID_NDK_HOME/toolchains" ]; then
    NDK="$ANDROID_NDK_HOME"
else
    NDK="$(ls -d "$SDK"/ndk/* 2>/dev/null | sort -V | tail -1)"
fi
BT="$(ls -d "$SDK"/build-tools/* 2>/dev/null | sort -V | tail -1)"
if [ -f "$SDK/platforms/android-35/android.jar" ]; then
    PLATFORM_JAR="$SDK/platforms/android-35/android.jar"
else
    PLATFORM_JAR="$(ls "$SDK"/platforms/android-*/android.jar | sort -V | tail -1)"
fi
TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
[ -x "$TC/clang++" ] || TC="$NDK/toolchains/llvm/prebuilt/linux-x86_64/bin"
ZIP="$(command -v zip || true)"
JAVA_BIN="${JAVA_HOME:+$JAVA_HOME/bin/}"
KEYTOOL="${JAVA_BIN}keytool"
APKSIGNER="$BT/apksigner"

echo "[1/6] Проверка окружения"
for x in "$TC/clang++" "$TC/llvm-strip" "$BT/aapt2" "$BT/zipalign" "$APKSIGNER" "$PLATFORM_JAR"; do
    [ -e "$x" ] || { echo "не найдено: $x"; exit 1; }
done
command -v "$KEYTOOL" >/dev/null || { echo "не найден keytool (нужна Java JDK)"; exit 1; }
[ -n "$ZIP" ] || { echo "не найдена утилита zip"; exit 1; }

# Ассеты движка: шрифт, модели Sculta, воксельные пропсы
if [ ! -f assets/font.bin ]; then
    echo "нет assets/font.bin — генерирую (python3 scripts/gen_font.py)"
    python3 scripts/gen_font.py
fi
if [ ! -f assets/models.bin ] || [ ! -f assets/props.bin ]; then
    echo "нет assets/models.bin / props.bin — упаковываю модели Sculta (node scripts/sculta_pack.mjs build/models assets)"
    node scripts/sculta_pack.mjs build/models assets
fi
if [ ! -f res/mipmap-xxxhdpi/ic_launcher.png ]; then
    python3 scripts/gen_icon.py
fi

OUT="build/android"
rm -rf "$OUT"
mkdir -p "$OUT/lib/arm64-v8a" "$OUT/lib/x86_64"
ABIS="${ABIS:-arm64-v8a x86_64}"

SRC="src/audio.cpp src/world.cpp src/render.cpp src/game.cpp src/main.cpp src/platform_android.cpp"
COMMON="-std=c++17 -O2 -fPIC -shared -Wall -Wno-unused-function -Wno-unused-variable -Isrc -DNDEBUG \
        -ffunction-sections -fdata-sections -Wl,--gc-sections -Wl,-z,max-page-size=16384 -static-libstdc++"
LIBS="-lEGL -lGLESv3 -landroid -llog -laaudio -lm"
MIN_API=28

compile_abi() { # abi triple
    local abi="$1" triple="$2"
    echo "  $abi ..."
    "$TC/${triple}${MIN_API}-clang++" $COMMON $SRC -o "$OUT/lib/$abi/libliadown.so" $LIBS
    "$TC/llvm-strip" --strip-unneeded "$OUT/lib/$abi/libliadown.so"
}

echo "[2/6] Компиляция нативного кода (NDK: $NDK)"
for abi in $ABIS; do
    case "$abi" in
        arm64-v8a) compile_abi arm64-v8a aarch64-linux-android ;;
        x86_64)    compile_abi x86_64 x86_64-linux-android ;;
        *) echo "неизвестный ABI: $abi"; exit 1 ;;
    esac
done
rmdir "$OUT/lib/x86_64" 2>/dev/null || true
ls -la "$OUT/lib"/*/libliadown.so

echo "[3/6] Ресурсы и манифест (aapt2)"
"$BT/aapt2" compile --dir res -o "$OUT/res.zip"
"$BT/aapt2" link -o "$OUT/base.apk" \
    -I "$PLATFORM_JAR" \
    --manifest AndroidManifest.xml \
    -A assets \
    -R "$OUT/res.zip" \
    --min-sdk-version "$MIN_API" --target-sdk-version 35 \
    --version-code 1 --version-name 1.0

echo "[4/6] Упаковка .so в APK"
cp "$OUT/base.apk" "$OUT/unsigned.apk"
( cd "$OUT" && "$ZIP" -q -0 -r unsigned.apk lib )

echo "[5/6] Выравнивание (zipalign -P 16 4)"
"$BT/zipalign" -f -P 16 4 "$OUT/unsigned.apk" "$OUT/aligned.apk"

echo "[6/6] Подпись (apksigner, debug-ключ)"
# Ключ хранится отдельно от build/android, чтобы переживать чистые сборки (и кэшироваться в CI):
# с ним все сборки имеют одинаковую подпись и ставятся обновлением поверх старой версии.
KEYDIR="build/keystore"
mkdir -p "$KEYDIR"
KS="$KEYDIR/debug.keystore"
KSPASS_FILE="$KEYDIR/keystore.pass"
if [ ! -f "$KS" ]; then
    # случайный пароль для отладочного ключа хранится рядом с ним и не попадает в репозиторий/вывод
    ( umask 077; head -c 18 /dev/urandom | base64 | tr -d '/+=' > "$KSPASS_FILE"; echo >> "$KSPASS_FILE" )
    "$KEYTOOL" -genkeypair -keystore "$KS" -alias liadown-debug -keyalg RSA -keysize 2048 -validity 10000 \
        -dname "CN=LiaDown Debug, O=LiaDown, C=RU" \
        -storepass:file "$KSPASS_FILE" -keypass:file "$KSPASS_FILE" >/dev/null 2>&1
fi
"$APKSIGNER" sign --ks "$KS" --ks-key-alias liadown-debug \
    --ks-pass "file:$KSPASS_FILE" \
    --out build/LiaDown.apk "$OUT/aligned.apk"
"$APKSIGNER" verify build/LiaDown.apk
echo "Готово: build/LiaDown.apk ($(du -h build/LiaDown.apk | cut -f1))"
"$BT/aapt2" dump badging build/LiaDown.apk 2>/dev/null | grep -E "^(package|native-code|sdkVersion|targetSdkVersion|application-label:)" || true
