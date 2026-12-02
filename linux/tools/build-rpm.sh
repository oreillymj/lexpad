#!/bin/sh
# Builds RPMs for Fedora / Rocky Linux / RHEL.
# usage: tools/build-rpm.sh <version> [image ...]
#   <version>  e.g. 0.1.1+npp8.9.9.1
#   image      container images to build in (default: fedora:latest rockylinux/rockylinux:9 rockylinux/rockylinux:10)
#
# Each RPM is compiled inside a container of its target distro so it links against that
# distro's glibc and GTK. Needs docker or podman. On an RPM-based system you can also build natively:
#   rpmbuild -bb --define "_sourcedir $PWD/build/rpm" packaging/notepadpp-linux.spec
# PLUGINS=0 in the environment leaves out the bundled plugins (the linux/plugins submodule).
set -e
VER="$1"; shift
[ -n "$VER" ] || { echo "usage: $0 <version> [image ...]" >&2; exit 1; }
PKG=notepadpp-linux
PKGVER=${VER%%+*}            # 0.1.1
NPPVER=${VER#*+npp}          # 8.9.9.1
[ "$NPPVER" != "$VER" ] || NPPVER=unknown
IMAGES=${*:-fedora:latest rockylinux/rockylinux:9 rockylinux/rockylinux:10}
ENGINE=$(command -v podman || command -v docker) || { echo "docker or podman is required" >&2; exit 1; }

HERE=$(cd "$(dirname "$0")/.." && pwd)        # linux/
NPP=$(cd "$HERE/.." && pwd)                    # the notepad-plus-plus checkout
PLUGINS=${PLUGINS:-1}
OUT="$HERE/build/rpm"
[ -f "$HERE/build/data/.stamp" ] || { echo "run 'make data' first" >&2; exit 1; }
mkdir -p "$OUT"

# plugin sources are fetched here (with network) so the container builds work offline
PLUGIN_FILES=
if [ "$PLUGINS" = 1 ]; then
	NPP_LINUX="$HERE" NPP_BUILD="$HERE/build" bash "$HERE/plugins/build-all.sh" >/dev/null ||
		{ echo "plugin build failed; see linux/plugins/build-all.sh" >&2; exit 1; }
	PLUGIN_FILES="linux/plugins linux/build/plugins-src"
fi

# source tarball: linux/ (with the prepared data and plugin sources), Scintilla, Lexilla and
# resource.h (the Notepad++ version)
TARBALL="$OUT/$PKG-$PKGVER.tar.gz"
( cd "$NPP" && tar czf "$TARBALL" \
	--exclude='*.o' --exclude='*.a' --exclude='.git' \
	--transform "s,^,$PKG-$PKGVER/," \
	linux/Makefile linux/README.md linux/packaging linux/sdk linux/src linux/tools linux/build/data \
	scintilla lexilla PowerEditor/src/resource.h $PLUGIN_FILES )
cp "$HERE/packaging/$PKG.spec" "$OUT/"
echo "source: $TARBALL"

for img in $IMAGES; do
	echo "=== building in $img"
	"$ENGINE" run --rm -v "$OUT:/out:z" -e PKGVER="$PKGVER" -e NPPVER="$NPPVER" -e PLUGINS="$PLUGINS" -e HOSTUID="$(id -u)" -e HOSTGID="$(id -g)" \
		"$img" sh -ec '
		with=$([ "$PLUGINS" = 1 ] && echo with || echo without)
		# the spec'"'"'s BuildRequires, for this distro and with/without the plugins
		dnf -y -q install rpm-build "dnf-command(builddep)" >/dev/null
		dnf -y -q builddep -D "_${with}_plugins 1" -D "pkgver $PKGVER" -D "upstreamver $NPPVER" /out/notepadpp-linux.spec >/dev/null
		mkdir -p ~/rpmbuild/SOURCES
		cp /out/notepadpp-linux-$PKGVER.tar.gz ~/rpmbuild/SOURCES/
		with=--$with
		rpmbuild -bb --quiet $with plugins --define "pkgver $PKGVER" --define "upstreamver $NPPVER" /out/notepadpp-linux.spec
		for f in ~/rpmbuild/RPMS/*/*.rpm; do cp "$f" /out/; chown "$HOSTUID:$HOSTGID" "/out/$(basename "$f")"; echo "built build/rpm/$(basename "$f")"; done
	'
done
