#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"/..
(cd linux-kit/isolation && sha256sum -c SHA256SUMS)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
dest=$root/usr/lib/fengbro
doc=$root/usr/share/doc/fengbro
install -d "$root/DEBIAN" "$dest" "$doc" "$root/usr/bin" "$root/usr/share/applications" "$root/usr/share/icons/hicolor/256x256/apps"
install -m755 -s build/mumble "$dest/fengbro"
ln -s ../lib/fengbro/fengbro "$root/usr/bin/fengbro"
cp -r linux-kit/isolation "$dest/"
install -m644 mumble/src/mumble/fengbro.png "$root/usr/share/icons/hicolor/256x256/apps/fengbro.png"
install -m644 mumble/LICENSE "$doc/copyright"
install -m644 mumble/3rdparty/rnnoise-src/COPYING "$doc/RNNoise.txt"
install -m644 mumble/3rdparty/smallft/LICENSE "$doc/smallft.txt"
install -m644 linux-kit/README.md "$doc/README.md"
install -m644 linux-kit/fengbro.desktop "$root/usr/share/applications/"
install -m644 linux-kit/control "$root/DEBIAN/control"
find "$root" -type d -exec chmod 755 {} +
find "$root" -type f ! -name fengbro -exec chmod 644 {} +
dpkg-deb -Zgzip -z3 --root-owner-group --build "$root" FengBro-R8-Linux-amd64.deb
