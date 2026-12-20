#!/bin/sh
# Builds build-vitruvian/ablyss-package-manager_<version>-<release>_amd64.deb (run make -f Makefile.vitruvian first).
set -e
cd "$(dirname "$0")/.."
ver=$(tr -d 'v \r\n' < VERSION)-1
vos=$(dpkg-query -W -f='${Version}' vos)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
chmod 755 "$root"
mkdir -p "$root/DEBIAN" "$root/usr/bin" "$root/system/apps" "$root/system/data/ablyss_package_manager" \
	"$root/system/data/deskbar/menu/Applications" "$root/usr/share/vos/bundle-recipes"
install -m 755 build-vitruvian/Ablyss_Package_Manager "$root/system/apps/Ablyss_Package_Manager"
strip "$root/system/apps/Ablyss_Package_Manager"
xres -o "$root/system/apps/Ablyss_Package_Manager" build-vitruvian/app.rsrc
# apm: the same core without a window, for scripts (the installer's first start uses it)
install -m 755 build-vitruvian/apm "$root/usr/bin/apm"
strip "$root/usr/bin/apm"
install -m 644 catalog.json "$root/system/data/ablyss_package_manager/catalog.json"
ln -s ../../../../apps/Ablyss_Package_Manager "$root/system/data/deskbar/menu/Applications/Ablyss Package Manager"
# vos-bundle applies this setup recipe (data, not code) after the files are in
cat > "$root/usr/share/vos/bundle-recipes/ablyss-package-manager" <<'END'
# The icon, the signature and the version of the application, from its resources.
resattr /system/apps/Ablyss_Package_Manager
mimeset /system/apps/Ablyss_Package_Manager
END
chmod 644 "$root/usr/share/vos/bundle-recipes/ablyss-package-manager"
cat > "$root/DEBIAN/postinst" <<'END'
#!/bin/sh
# a .deb carries no file attributes, and icons and signatures are looked up in them: copied from the resources
resattr -O -o /system/apps/Ablyss_Package_Manager /system/apps/Ablyss_Package_Manager 2>/dev/null || true
END
chmod 755 "$root/DEBIAN/postinst"
cat > "$root/DEBIAN/control" <<EOC
Package: ablyss-package-manager
Version: $ver
Architecture: amd64
Maintainer: ablyssx74 <noreply@users.noreply.github.com>
Depends: vos (>= 0.7.0+git250), vos (<< 0.8~), libcurl4t64, libssl3t64, apt, pkexec
Section: admin
Priority: optional
Description: Ablyss Package Manager for Vitruvian
 Lists ablyssx74's apps that run on Vitruvian, installs and updates them from their releases after checking each
 download, shows what changed, and opens or uninstalls them.
EOC
out="build-vitruvian/ablyss-package-manager_${ver}_amd64.deb"
dpkg-deb --root-owner-group --build "$root" "$out"
