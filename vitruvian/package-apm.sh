#!/bin/sh
# Builds build-vitruvian/apm_<version>-<release>_amd64.deb: the command line apm and its catalog, without the window.
# Run make -f Makefile.vitruvian build-vitruvian/apm first. It is the package the system image carries, and what the
# first start of a new system fetches when the image has none. (The window's own package, ablyss-package-manager,
# does not contain apm, so the two never own the same file.)
set -e
cd "$(dirname "$0")/.."
ver=$(tr -d 'v \r\n' < VERSION)-1
vos=$(dpkg-query -W -f='${Version}' vos)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
chmod 755 "$root"
mkdir -p "$root/DEBIAN" "$root/usr/bin" "$root/usr/share/apm"
install -m 755 build-vitruvian/apm "$root/usr/bin/apm"
strip "$root/usr/bin/apm"
install -m 644 catalog.json "$root/usr/share/apm/catalog.json"
cat > "$root/DEBIAN/control" <<EOC
Package: apm
Version: $ver
Architecture: amd64
Maintainer: ablyssx74 <noreply@users.noreply.github.com>
Depends: vos (>= 0.7.0+git250), vos (<< 0.8~), libcurl4t64, libssl3t64
Section: admin
Priority: optional
Description: apm, Ablyss Package Manager on the command line
 Lists ablyssx74's apps that run on Vitruvian and installs or updates them from their releases after checking each
 download (apm list, apm install NAME, apm update). Used by the first start of a new system to install the apps that
 were chosen in the installer.
EOC
out="build-vitruvian/apm_${ver}_amd64.deb"
dpkg-deb --root-owner-group --build "$root" "$out"
