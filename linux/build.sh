#!/bin/bash
# NotepadPP_Linux: build wrapper around linux/Makefile.
#
#   linux/build.sh [options] [command] [args]
#
# Commands:
#   (none)             the editor and its data (build/notepadpp-linux), plus the plugins if enabled
#   editor             the editor and its data only
#   plugins            the bundled plugins only (build/plugins)
#   deb                the .deb (build/notepadpp-linux_<version>_<arch>.deb)
#   rpm [DISTS]        RPMs built in containers (docker or podman), e.g.
#                      linux/build.sh rpm "fedora:latest rockylinux/rockylinux:9"
#   run [FILE...]      build, then start the editor from the build directory
#   clean              remove build/ (the editor, plugins, packages, fetched plugin sources)
#   deps               which build packages are missing (Debian/Ubuntu)
#   version            the version that will be built
#   help               this text
#
# Options:
#   --with-plugins     build and package the plugins (needs the linux/plugins submodule:
#                      git submodule update --init linux/plugins)
#   --no-plugins       the editor alone (what CI builds); no submodule needed
#   Default: with plugins when the submodule is checked out, else without.
#
# Environment: JOBS (parallel jobs, default: number of CPUs).
set -euo pipefail
cd "$(dirname "$0")"

JOBS=${JOBS:-$(nproc 2>/dev/null || echo 4)}
PLUGINS_ARG=()
DEB_PACKAGES="build-essential pkg-config libgtk-3-dev imagemagick"
DEB_PLUGIN_PACKAGES="git cmake libpcre2-dev patch"

usage() { sed -n '2,/^set -e/p' "$0" | sed '$d; s/^# \{0,1\}//'; }

plugins_on() {
	case "${PLUGINS_ARG[0]:-}" in
		PLUGINS=1) return 0 ;;
		PLUGINS=0) return 1 ;;
	esac
	[ -f plugins/build-all.sh ]
}

check_deps() {
	command -v dpkg-query >/dev/null || { echo "Not a Debian/Ubuntu system: see README.md for the packages to install."; return 0; }
	local want="$DEB_PACKAGES" missing=()
	plugins_on && want="$want $DEB_PLUGIN_PACKAGES"
	for p in $want; do
		dpkg-query -W -f='${Status}' "$p" 2>/dev/null | grep -q "install ok installed" || missing+=("$p")
	done
	if [ ${#missing[@]} -eq 0 ]; then
		echo "All build packages are installed: $want"
	else
		echo "Missing packages: ${missing[*]}"
		echo "Install them with: sudo apt install ${missing[*]}"
		return 1
	fi
}

while [ $# -gt 0 ]; do
	case "$1" in
		--with-plugins)
			[ -f plugins/build-all.sh ] || { echo "The plugins are the linux/plugins submodule: git submodule update --init linux/plugins" >&2; exit 1; }
			PLUGINS_ARG=(PLUGINS=1); shift ;;
		--no-plugins) PLUGINS_ARG=(PLUGINS=0); shift ;;
		--) shift; break ;;
		-*) [ "$1" = -h ] || [ "$1" = --help ] && { usage; exit 0; }; echo "unknown option: $1" >&2; exit 2 ;;
		*) break ;;
	esac
done

MAKE=(make -j"$JOBS" "${PLUGINS_ARG[@]}")
cmd=${1:-all}
[ $# -gt 0 ] && shift
case "$cmd" in
	all)        "${MAKE[@]}" all ;;
	editor)     "${MAKE[@]}" editor ;;
	plugins)    "${MAKE[@]}" plugins ;;
	deb)        "${MAKE[@]}" deb ;;
	rpm)        if [ $# -gt 0 ]; then "${MAKE[@]}" rpm DISTS="$*"; else "${MAKE[@]}" rpm; fi ;;
	run)        "${MAKE[@]}" all && exec ./build/notepadpp-linux -multiInst "$@" ;;
	clean)      make clean ;;
	deps)       check_deps ;;
	version)    make -s version ;;
	help)       usage ;;
	*)          echo "unknown command: $cmd" >&2; usage >&2; exit 2 ;;
esac
