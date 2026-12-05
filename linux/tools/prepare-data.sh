#!/bin/sh
# Copies Notepad++'s language/theme/API definitions, converts its toolbar and tab icons to PNG
# and adds the port's own application icon.
# usage: prepare-data.sh <upstream-dir> <out-dir>
set -e
UP="$1"
OUT="$2"
ICO="$UP/PowerEditor/src/icons"

command -v convert >/dev/null || { echo "ImageMagick (convert) is required: sudo apt install imagemagick" >&2; exit 1; }

rm -rf "$OUT"
mkdir -p "$OUT/themes" "$OUT/APIs" "$OUT/icons/toolbar" "$OUT/icons/toolbar-dark" "$OUT/icons/tabbar" "$OUT/icons/hicolor"

cp "$UP/PowerEditor/src/langs.model.xml"   "$OUT/langs.xml"
cp "$UP/PowerEditor/src/stylers.model.xml" "$OUT/stylers.xml"
cp "$UP/PowerEditor/installer/themes/"*.xml "$OUT/themes/"
cp "$UP/PowerEditor/installer/APIs/"*.xml   "$OUT/APIs/"
# Function List parsers (View > Function List)
mkdir -p "$OUT/functionList"
cp "$UP/PowerEditor/installer/functionList/"*.xml "$OUT/functionList/"

# pick the frame of an .ico whose width is $2 (or the largest one)
frame() {
	identify -format '%p %w\n' "$1" 2>/dev/null | awk -v want="$2" '
		{ if ($2 == want) hit = $1; if ($2 > max) { max = $2; big = $1 } }
		END { print (hit != "" ? hit : big) }'
}

for f in "$ICO"/light/toolbar/filled/*_off.ico; do
	n=$(basename "$f" _off.ico)
	convert "$f[$(frame "$f" 20)]" "$OUT/icons/toolbar/$n.png"
done
for f in "$ICO"/dark/toolbar/filled/*_off.ico; do
	n=$(basename "$f" _off.ico)
	convert "$f[$(frame "$f" 20)]" "$OUT/icons/toolbar-dark/$n.png"
done

for n in saved unsaved readonly; do
	f="$ICO/standard/tabbar/$n.ico"
	convert "$f[$(frame "$f" 16)]" "$OUT/icons/tabbar/$n.png"
done

# the port's own application icon (packaging/icons, rendered from notepadpp-linux.svg)
APPICONS="$(dirname "$0")/../packaging/icons"
cp "$APPICONS/256.png" "$OUT/icons/app.png"
for s in 16 32 48 64 128 256; do
	cp "$APPICONS/$s.png" "$OUT/icons/hicolor/$s.png"
done
echo "data prepared in $OUT"
