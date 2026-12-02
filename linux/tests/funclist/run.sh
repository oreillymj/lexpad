#!/bin/bash
# Runs Notepad++'s own Function List unit tests (PowerEditor/Test/FunctionList in the
# notepad-plus-plus repository) against src/funclist.cpp's parser.
# usage: tests/funclist/run.sh [notepad-plus-plus checkout] [functionList dir]
#        (default: the checkout this linux/ folder is in)
# Each <lang>/unitTest (and <lang>/<case>/unitTest) is parsed with <lang>.xml and the result
# compared with unitTest.expected.result, as Notepad++'s unitTest.ps1 does.
set -u
HERE=$(cd "$(dirname "$0")/../.." && pwd)
NPP=${1:-$HERE/..}
FL=${2:-$NPP/PowerEditor/installer/functionList}
T="$NPP/PowerEditor/Test/FunctionList"
BIN=$(mktemp -d)/funclist_test
g++ -std=c++17 -O1 -DFUNCLIST_TEST -DGTK -I"$HERE/src" -I"$HERE/sdk/include" \
	-I"$HERE/../scintilla/include" -I"$HERE/../lexilla/include" \
	$(pkg-config --cflags gtk+-3.0) "$HERE/src/funclist.cpp" -o "$BIN" $(pkg-config --libs glib-2.0) || exit 2

parser_for() {
	case "$1" in
		javascript) echo javascript.js.xml ;;
		udl-NppExec) echo nppexec.xml ;;
		udl-*) echo "" ;;
		*) echo "$1.xml" ;;
	esac
}

pass=0 fail=0 skip=0
check() {   # <dir> <lang>
	local dir=$1 lang=$2 xml
	[ -f "$dir/unitTest" ] || return
	xml=$(parser_for "$lang")
	if [ -z "$xml" ] || [ ! -f "$FL/$xml" ]; then
		echo "SKIP ${dir#$T/} (no parser ${xml:-for $lang})"; skip=$((skip + 1)); return
	fi
	got=$("$BIN" "$FL/$xml" "$dir/unitTest" | sed 's/\\r\\n/\\n/g')
	want=$(tr -d '\r' < "$dir/unitTest.expected.result" | sed 's/\\r\\n/\\n/g')
	if [ "$got" = "$want" ]; then
		pass=$((pass + 1))
	else
		fail=$((fail + 1))
		echo "FAIL ${dir#$T/}"
		echo "  want: ${want:0:400}"
		echo "  got:  ${got:0:400}"
	fi
}
for d in "$T"/*/; do
	lang=$(basename "$d")
	check "${d%/}" "$lang"
	for s in "$d"*/; do [ -d "$s" ] && check "${s%/}" "$lang"; done
done
echo "Function List unit tests: $pass passed, $fail failed, $skip skipped"
[ $fail -eq 0 ]
