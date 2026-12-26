#!/bin/bash
# Baut das AppImage nach releases/ und prüft es auf Pfade des Baurechners.
# Aufruf: TOOLS=<Ordner mit linuxdeploy und linuxdeploy-plugin-qt> packaging/build-appimage.sh
set -euo pipefail

SRC="$(cd "$(dirname "$0")/.." && pwd)"
TOOLS="$(cd "${TOOLS:?TOOLS fehlt}" && pwd)"
VERSION="$(sed -n 's/^project(.*VERSION \([0-9.]*\).*/\1/p' "$SRC/CMakeLists.txt")"
NAME="quavel-noten-$VERSION-x86_64.AppImage"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

cmake -S "$SRC" -B "$WORK/build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build "$WORK/build" --parallel --target quavel-noten
DESTDIR="$WORK/AppDir" cmake --install "$WORK/build"

export QMAKE="${QMAKE:-/usr/lib/qt6/bin/qmake}"
export EXTRA_QT_MODULES="svg" EXTRA_QT_PLUGINS="svg"
export EXTRA_PLATFORM_PLUGINS="libqwayland-generic.so;libqwayland-egl.so;libqoffscreen.so"
export APPIMAGE_EXTRACT_AND_RUN=1 PATH="$TOOLS:$PATH"

cd "$WORK"
LDAI_OUTPUT="$WORK/$NAME" "$TOOLS/linuxdeploy-x86_64.AppImage" --appdir "$WORK/AppDir" \
  --desktop-file "$WORK/AppDir/usr/share/applications/quavel-noten.desktop" \
  --icon-file "$WORK/AppDir/usr/share/icons/hicolor/scalable/apps/quavel-noten.svg" \
  --executable "$(command -v pdfinfo)" --executable "$(command -v pdftoppm)" \
  --plugin qt --output appimage

chmod +x "$NAME"
"./$NAME" --appimage-extract > /dev/null
if grep -rlaF -e "$HOME" -e "$SRC" -e "$WORK" -e "/home/" squashfs-root; then
  echo "Abbruch: Pfade des Baurechners im Paket." >&2
  exit 1
fi

mkdir -p "$SRC/releases"
mv -f "$NAME" "$SRC/releases/$NAME"
(cd "$SRC/releases" && sha256sum "$NAME" > "$NAME.sha256")
echo "Fertig: releases/$NAME"
