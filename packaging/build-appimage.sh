#!/bin/bash
# Baut das AppImage nach releases/ und prüft es auf Pfade des Baurechners.
# Aufruf: TOOLS=<Ordner mit linuxdeploy und linuxdeploy-plugin-qt> [OUT=<Zielordner>] packaging/build-appimage.sh
set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
TOOLS="$(cd "${TOOLS:?TOOLS fehlt}" && pwd)"
VERSION="$(sed -n 's/^project(.*VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")"
NAME="quavel-noten-$VERSION-x86_64.AppImage"
OUT="${OUT:-$SRC/releases}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

cmake -S "$SRC" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DSOURCE_URL="${SOURCE_URL:-}"
cmake --build "$WORK/build" --parallel --target quavel-noten
DESTDIR="$WORK/AppDir" cmake --install "$WORK/build"

export QMAKE="${QMAKE:-/usr/lib/qt6/bin/qmake}"
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so;libqwayland-egl.so;libqoffscreen.so"
export APPIMAGE_EXTRACT_AND_RUN=1 PATH="$TOOLS:$PATH"

# Qt lädt OpenSSL erst zur Laufzeit, linuxdeploy findet es deshalb nicht von selbst.
LIBS="$(dirname "$(ldconfig -p | sed -n 's/.*libssl\.so\.3 .*x86-64.* => //p' | head -1)")"

cd "$WORK"
"$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$WORK/AppDir" \
  --desktop-file "$WORK/AppDir/usr/share/applications/quavel-noten.desktop" \
  --icon-file "$WORK/AppDir/usr/share/icons/hicolor/scalable/apps/quavel-noten.svg" \
  --executable "$(command -v pdfinfo)" --executable "$(command -v pdftoppm)" \
  --executable "$(command -v pdftotext)" \
  --library "$LIBS/libssl.so.3" --library "$LIBS/libcrypto.so.3" \
  --plugin qt

# Nur Bildformate, die das Programm liest. Jedes weitere Plugin wäre unnötige Angriffsfläche.
PLUGINS="$WORK/AppDir/usr/plugins"
find "$PLUGINS/imageformats" -type f ! -name libqgif.so ! -name libqjpeg.so ! -name libqtiff.so ! -name libqwebp.so -delete
rm -rf "$PLUGINS/iconengines"
rm -f "$WORK/AppDir/usr/lib/"libQt6Svg.so* "$WORK/AppDir/usr/lib/"libmng.so*

LDAI_OUTPUT="$WORK/$NAME" "$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$WORK/AppDir" --output appimage

chmod +x "$NAME"
"./$NAME" --appimage-extract > /dev/null
if grep -rlaF -e "$HOME" -e "$SRC" -e "$WORK" -e "/home/" squashfs-root; then
  echo "Abbruch: Pfade des Baurechners im Paket." >&2
  exit 1
fi

test -f squashfs-root/usr/share/doc/quavel-noten/COPYING
test -f squashfs-root/usr/plugins/tls/libqopensslbackend.so
test -f squashfs-root/usr/lib/libssl.so.3

mkdir -p "$OUT"
mv -f "$NAME" "$OUT/$NAME"
(cd "$OUT" && sha256sum "$NAME" > "$NAME.sha256")
echo "Fertig: $NAME"
