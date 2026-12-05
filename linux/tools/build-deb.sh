#!/bin/sh
# Builds build/notepadpp-linux_<version>_<arch>.deb from build/notepadpp-linux and build/data
# usage: build-deb.sh <version> [plugins: 1 to bundle build/plugins (default), 0 without]
set -e
VER="$1"
WITH_PLUGINS="${2:-1}"
PKG=notepadpp-linux
ARCH=$(dpkg --print-architecture)
STAGE="build/deb/${PKG}_${VER}_${ARCH}"

rm -rf build/deb
mkdir -p "$STAGE/DEBIAN" "$STAGE/usr/bin" "$STAGE/usr/share/$PKG" "$STAGE/usr/share/applications" \
         "$STAGE/usr/share/doc/$PKG" "$STAGE/usr/share/metainfo"

install -m 755 build/notepadpp-linux "$STAGE/usr/bin/notepadpp-linux"
strip --strip-unneeded "$STAGE/usr/bin/notepadpp-linux"

# bundled plugins: usr/lib/notepadpp-linux/plugins/<Name>/<Name>.so
for d in build/plugins/*/; do
	[ "$WITH_PLUGINS" = 1 ] && [ -d "$d" ] || continue
	n=$(basename "$d")
	[ -f "$d$n.so" ] || continue
	install -d "$STAGE/usr/lib/$PKG/plugins/$n"
	for f in "$d"*; do install -m644 "$f" "$STAGE/usr/lib/$PKG/plugins/$n/"; done   # .so plus e.g. help files
	strip --strip-unneeded "$STAGE/usr/lib/$PKG/plugins/$n/$n.so"
done

cp -r build/data/langs.xml build/data/stylers.xml build/data/themes build/data/APIs build/data/functionList "$STAGE/usr/share/$PKG/"
mkdir -p "$STAGE/usr/share/$PKG/icons"
cp -r build/data/icons/toolbar build/data/icons/toolbar-dark build/data/icons/tabbar build/data/icons/app.png "$STAGE/usr/share/$PKG/icons/"
for s in 16 32 48 64 128 256; do
	d="$STAGE/usr/share/icons/hicolor/${s}x${s}/apps"
	mkdir -p "$d"
	install -m 644 "build/data/icons/hicolor/$s.png" "$d/$PKG.png"
done
find "$STAGE/usr/share" -type f -exec chmod 644 {} +
find "$STAGE/usr/share" -type d -exec chmod 755 {} +

install -m 644 packaging/org.notepadpp_linux.Editor.desktop "$STAGE/usr/share/applications/"
install -m 644 packaging/org.notepadpp_linux.Editor.metainfo.xml "$STAGE/usr/share/metainfo/"
install -m 644 packaging/copyright "$STAGE/usr/share/doc/$PKG/copyright"
if [ "$WITH_PLUGINS" = 1 ] && [ -f plugins/copyright ]; then
	{ echo; cat plugins/copyright; } >> "$STAGE/usr/share/doc/$PKG/copyright"
fi
gzip -9n -c packaging/changelog > "$STAGE/usr/share/doc/$PKG/changelog.gz"
chmod 644 "$STAGE/usr/share/doc/$PKG/changelog.gz"

# shared library dependencies
TMP=$(mktemp -d)
mkdir -p "$TMP/debian"
printf 'Source: %s\n\nPackage: %s\nArchitecture: any\n' "$PKG" "$PKG" > "$TMP/debian/control"
# plugins import SendMessageW etc. from the editor itself; dpkg-shlibdeps only warns about those
BINS=$(find "$STAGE/usr/bin/notepadpp-linux" "$STAGE/usr/lib" -type f \( -name notepadpp-linux -o -name '*.so' \) 2>/dev/null | sed "s#^#$PWD/#")
DEPS=$(cd "$TMP" && dpkg-shlibdeps -O $BINS 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
rm -rf "$TMP"
[ -n "$DEPS" ] || DEPS="libc6, libgtk-3-0t64 | libgtk-3-0, libglib2.0-0t64 | libglib2.0-0, libstdc++6"

SIZE=$(du -sk "$STAGE/usr" | cut -f1)
cat > "$STAGE/DEBIAN/control" <<EOF
Package: $PKG
Version: $VER
Section: editors
Priority: optional
Architecture: $ARCH
Installed-Size: $SIZE
Depends: $DEPS
Recommends: policykit-1 | pkexec, libgit2-1.9 | libgit2-1.8 | libgit2-1.7 | libgit2-1.5 | libgit2-1.1, libsqlite3-0, curl
Maintainer: NotepadPP_Linux <noreply@localhost>
Homepage: https://github.com/oreillymj/notepad-plus-plus/tree/linux-port
Description: NotepadPP_Linux source code editor - native GTK 3
 A native Linux (GTK 3) source code editor derived from the Notepad++
 source code. It uses Scintilla and Lexilla (including Notepad++'s
 user-defined-language lexer), and reads Notepad++'s langs.xml, stylers.xml,
 themes and auto-completion API files. Notepad++ is a trademark of Don Ho;
 this project is not affiliated with or endorsed by the Notepad++ project.
 .
 Features: tabs, syntax highlighting for ~90 languages, all of Notepad++'s themes,
 code folding, bookmarks, change history, smart highlighting, brace matching,
 multi-caret and column (Alt+drag) editing, Find / Replace / Find in Files /
 Mark with Normal, Extended and PCRE regular-expression modes, search results
 panel, macros, auto-completion and call tips, encodings (ANSI, UTF-8,
 UTF-8-BOM, UTF-16 LE/BE), EOL conversion, line operations, printing and
 session restore.
EOF

dpkg-deb --build --root-owner-group "$STAGE" "build/${PKG}_${VER}_${ARCH}.deb"
echo "built build/${PKG}_${VER}_${ARCH}.deb"
