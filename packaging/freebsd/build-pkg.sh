#!/bin/sh
set -eu

BUILD_DIR="${1:-build-freebsd}"
OUT_DIR="${2:-dist-freebsd}"
VERSION="1.0.0"
ABI="$(pkg config ABI)"
QT6_VER="$(pkg query '%v' qt6-base || echo '6.7.0')"

rm -rf stage-freebsd "$OUT_DIR"
mkdir -p stage-freebsd "$OUT_DIR"

DESTDIR="$(pwd)/stage-freebsd" cmake --install "$BUILD_DIR"

cat > +MANIFEST <<EOF
name: openlightshot
version: "${VERSION}"
origin: graphics/openlightshot
comment: "Open-source Lightshot clone with Google Drive link sharing"
www: "https://github.com/said19605353gemini-cell/OpenLightshot"
maintainer: "said.1960.53.53.gemini@gmail.com"
prefix: /usr/local
abi: "${ABI}"
desc: <<EOD
OpenLightshot is an open-source C++ screenshot & annotation tool with
Google Drive public/private link sharing.
EOD
deps: {
  qt6-base: { origin: "devel/qt6-base", version: "${QT6_VER}" }
}
EOF

cat > stage-plist.txt <<EOF
bin/openlightshot
share/applications/openlightshot.desktop
share/icons/hicolor/256x256/apps/openlightshot.png
share/doc/OpenLightshot/LICENSE
share/doc/OpenLightshot/README.md
EOF

pkg create -M +MANIFEST -r stage-freebsd -p stage-plist.txt -o "$OUT_DIR"

for f in "$OUT_DIR"/openlightshot-*.pkg; do
  if [ -f "$f" ]; then
    mv "$f" "$OUT_DIR/OpenLightshot-FreeBSD-amd64.pkg"
  fi
done

tar -C stage-freebsd -cJf "$OUT_DIR/OpenLightshot-FreeBSD-amd64.tar.xz" usr
rm -f +MANIFEST stage-plist.txt
ls -la "$OUT_DIR"
