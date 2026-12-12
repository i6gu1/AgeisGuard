#!/bin/bash
# Builds the AegisGuard Android APK without Gradle, using the Android SDK
# build-tools (aapt, dx/d8) and a plain JDK.
#
# Required environment (searched automatically when possible):
#   ANDROID_SDK_ROOT or ANDROID_HOME  - Android SDK location
#   ANDROID_JAR                      - android.jar of any API >= 26
#   AAPT, DX                         - tool overrides
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
OUT="$ROOT/build"
DIST="$ROOT/dist"

SDK="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-/usr/lib/android-sdk}}"

find_tool() {
    local name="$1"
    shift
    for c in "$@"; do
        [ -x "$c" ] && { echo "$c"; return 0; }
    done
    command -v "$name" 2>/dev/null
}

BT="$(ls -d "$SDK"/build-tools/*/ 2>/dev/null | sort -V | tail -1 || true)"
AAPT="${AAPT:-$(find_tool aapt "${BT:+$BT/aapt}" "$SDK/build-tools/debian/aapt")}"
DX="${DX:-$(find_tool dx "${BT:+$BT/dx}" "$SDK/build-tools/debian/dx")}"
ANDROID_JAR="${ANDROID_JAR:-$(ls "$SDK"/platforms/*/android.jar 2>/dev/null | sort -V | tail -1)}"

[ -n "$AAPT" ] && [ -x "$AAPT" ] || { echo "aapt not found" >&2; exit 1; }
[ -n "$DX" ] && [ -x "$DX" ] || { echo "dx/d8 not found" >&2; exit 1; }
[ -n "$ANDROID_JAR" ] && [ -f "$ANDROID_JAR" ] || { echo "android.jar not found" >&2; exit 1; }

echo "==> aapt:        $AAPT"
echo "==> dx:          $DX"
echo "==> android.jar: $ANDROID_JAR"

rm -rf "$OUT"
mkdir -p "$OUT/gen" "$OUT/classes" "$OUT/assets" "$DIST"
cp "$ROOT/../assets/blocklists/adult_domains.txt" "$OUT/assets/adult_domains.txt"

echo "==> Packaging resources"
"$AAPT" package -f -m \
    -J "$OUT/gen" \
    -M "$ROOT/AndroidManifest.xml" \
    -S "$ROOT/res" \
    -A "$OUT/assets" \
    -I "$ANDROID_JAR" \
    -F "$OUT/app.unaligned.apk"

echo "==> Compiling Java"
javac -source 8 -target 8 -encoding UTF-8 -nowarn \
    -classpath "$ANDROID_JAR" \
    -d "$OUT/classes" \
    $(find "$ROOT/src" "$OUT/gen" -name '*.java')

echo "==> Converting to DEX"
"$DX" --dex --min-sdk-version=21 --output="$OUT/classes.dex" "$OUT/classes"

echo "==> Assembling APK"
cp "$OUT/app.unaligned.apk" "$OUT/app.apk"
(cd "$OUT" && zip -q app.apk classes.dex)

KEYSTORE="$OUT/aegisguard.keystore"
if [ ! -f "$KEYSTORE" ]; then
    echo "==> Creating signing key"
    keytool -genkeypair -keystore "$KEYSTORE" -storepass aegisguard \
        -alias aegisguard -keypass aegisguard -keyalg RSA -keysize 2048 \
        -validity 10000 \
        -dname "CN=AegisGuard, OU=L House, O=L House, C=SA" >/dev/null
fi

echo "==> Signing"
jarsigner -keystore "$KEYSTORE" -storepass aegisguard -keypass aegisguard \
    "$OUT/app.apk" aegisguard >/dev/null

cp "$OUT/app.apk" "$DIST/aegisguard-android.apk"
echo "==> Done: $DIST/aegisguard-android.apk"
