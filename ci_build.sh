#!/usr/bin/env bash
# Облачная сборка LiaDown (GitHub Actions, ubuntu-latest):
#   1) если в репозитории ещё нет исходников (src/main.cpp) — скачивает архив и коммитит их в main;
#   2) доустанавливает зависимости (Pillow, шрифт, Android NDK 28.2, build-tools 36);
#   3) генерирует ассеты из Sculta, собирает и подписывает APK (build/LiaDown.apk).
# Запускается из workflow .github/workflows/build-apk.yml:  bash ci_build.sh
set -euo pipefail
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

TARBALL_URL="${LIADOWN_TARBALL_URL:-https://envs.sh/ai4YucoZ.gz}"
TARBALL_SHA256="${LIADOWN_TARBALL_SHA256:-4c892291e2f316d862741f84a19f19b940b6214c30a631bd988f25246b8d4281}"

# 1. Импорт исходников (один раз)
if [ ! -f src/main.cpp ]; then
    echo "=== [1/5] Импорт исходников из архива"
    TMP="$(mktemp -d)"
    ARCH="$(mktemp)"
    curl -fsSL -A "curl/8" -o "$ARCH" "$TARBALL_URL"
    echo "$TARBALL_SHA256  $ARCH" | sha256sum -c -
    tar -xzf "$ARCH" -C "$TMP"
    rm -f "$ARCH"
    # .github/workflows не трогаем: workflow-файлы меняет только пользователь
    ( cd "$TMP" && tar --exclude='./.github/workflows' --exclude='./.github/workflows/*' -cf - . ) | tar -xf - -C .
    rm -rf "$TMP"
    chmod +x build_apk.sh ci_build.sh 2>/dev/null || true
    if [ -n "${GITHUB_ACTIONS:-}" ]; then
        git config user.name "github-actions[bot]"
        git config user.email "41898282+github-actions[bot]@users.noreply.github.com"
        git add -A
        git status --short | head -50
        git commit -m "Импорт исходников LiaDown" || true
        git push origin HEAD:main || echo "WARN: не удалось запушить импорт, продолжаю сборку"
    fi
fi

# 2. Зависимости
echo "=== [2/5] Зависимости"
python3 -c "import PIL" 2>/dev/null || {
    python3 -m pip install --quiet pillow --break-system-packages 2>/dev/null \
        || python3 -m pip install --quiet --user pillow
}
command -v zip >/dev/null || { sudo apt-get update -qq && sudo apt-get install -y -qq zip; }
[ -f /usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf ] || {
    sudo apt-get update -qq && sudo apt-get install -y -qq fonts-dejavu-core
}
command -v node >/dev/null || { echo "не найден node"; exit 1; }
command -v keytool >/dev/null || { echo "не найден keytool (JDK)"; exit 1; }

SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Android/Sdk}}"
export ANDROID_SDK_ROOT="$SDK" ANDROID_HOME="$SDK"
if [ ! -f "$SDK/platforms/android-35/android.jar" ] || [ ! -x "$SDK/build-tools/36.0.0/aapt2" ] \
   || [ ! -d "$SDK/ndk/28.2.13676358/toolchains" ]; then
    SDKMAN="$(command -v sdkmanager || true)"
    [ -n "$SDKMAN" ] || SDKMAN="$(ls "$SDK"/cmdline-tools/*/bin/sdkmanager 2>/dev/null | sort -V | tail -1 || true)"
    if [ -z "$SDKMAN" ]; then
        echo "Ставлю Android command-line tools..."
        mkdir -p "$SDK/cmdline-tools"
        curl -fsSL -o /tmp/clt.zip https://dl.google.com/android/repository/commandlinetools-linux-11076708_latest.zip
        rm -rf "$SDK/cmdline-tools/cmdline-tools" "$SDK/cmdline-tools/latest"
        unzip -q /tmp/clt.zip -d "$SDK/cmdline-tools"
        mv "$SDK/cmdline-tools/cmdline-tools" "$SDK/cmdline-tools/latest"
        SDKMAN="$SDK/cmdline-tools/latest/bin/sdkmanager"
    fi
    yes | "$SDKMAN" --licenses >/dev/null 2>&1 || true
    "$SDKMAN" --install "platforms;android-35" "build-tools;36.0.0" "ndk;28.2.13676358" >/dev/null
fi
export ANDROID_NDK_HOME="$SDK/ndk/28.2.13676358"
echo "SDK=$SDK NDK=$ANDROID_NDK_HOME"

# 3. Ассеты: модели Sculta → models.bin/props.bin, шрифт, иконка
echo "=== [3/5] Ассеты из Sculta и генераторов"
[ -x tools/sculta/node_modules/.bin/sculta-3d ] || npm ci --prefix tools/sculta --no-audit --no-fund
mkdir -p build/models
S=tools/sculta/node_modules/.bin/sculta-3d
for m in hammer shotgun launcher sculptor; do
    "$S" eval --strict --out "build/models/$m.glb" "scripts/models/$m.sculta" > /dev/null 2>&1
done
for m in crate barrel generator totem lamp car; do
    "$S" eval --strict --out "build/models/prop_$m.glb" "scripts/models/props/$m.sculta" > /dev/null 2>&1
done
node scripts/sculta_pack.mjs build/models assets
python3 scripts/gen_font.py
python3 scripts/gen_icon.py

# 4. Сборка и подпись APK
echo "=== [4/5] Сборка APK"
bash ./build_apk.sh

# 5. Итог
echo "=== [5/5] Готово"
ls -la build/LiaDown.apk
