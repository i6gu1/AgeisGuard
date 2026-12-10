#!/bin/bash
# Builds the AegisGuard Debian package into dist/.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build"
# Stage outside the project tree: the project may live on a filesystem
# (NTFS/FAT) where Unix permissions cannot be represented, and dpkg-deb
# validates them.
STAGE="${TMPDIR:-/tmp}/aegisguard-deb-root"
DIST="$ROOT/dist"
VERSION="$(grep -m1 'project(AegisGuard VERSION' "$ROOT/CMakeLists.txt" | sed 's/.*VERSION \([0-9.]*\).*/\1/')"
ARCH="$(dpkg --print-architecture)"

echo "==> Building AegisGuard $VERSION for $ARCH"
cmake -S "$ROOT" -B "$BUILD" -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD" -j"$(nproc)"

echo "==> Staging package tree"
rm -rf "$STAGE"
DESTDIR="$STAGE" cmake --install "$BUILD" --prefix /usr

mkdir -p "$STAGE/DEBIAN"
INSTALLED_SIZE="$(du -sk "$STAGE" | cut -f1)"
sed -e "s/@VERSION@/$VERSION/" -e "s/@ARCH@/$ARCH/" -e "s/@SIZE@/$INSTALLED_SIZE/" \
    "$ROOT/installer/debian/control.in" > "$STAGE/DEBIAN/control"
cp "$ROOT/installer/debian/postinst" "$STAGE/DEBIAN/postinst"
cp "$ROOT/installer/debian/prerm" "$STAGE/DEBIAN/prerm"
cp "$ROOT/installer/debian/postrm" "$STAGE/DEBIAN/postrm"
chmod 755 "$STAGE/DEBIAN/postinst" "$STAGE/DEBIAN/prerm" "$STAGE/DEBIAN/postrm"
chmod 644 "$STAGE/DEBIAN/control"

echo "==> Building .deb"
mkdir -p "$DIST"
DEB="$DIST/aegisguard_${VERSION}_${ARCH}.deb"
dpkg-deb --root-owner-group -Zxz --build "$STAGE" "$DEB"
echo "==> Done: $DEB"
