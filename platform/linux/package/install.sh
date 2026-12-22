#!/bin/sh
set -eu

usage() {
	cat <<TEXT
Usage: $0 [--prefix FOLDER]

Installs the Solar2D Simulator into FOLDER/bin/Solar2D and adds it to the application menu.
FOLDER is ~/.local unless you give another one. uninstall.sh removes the installation.
TEXT
}

fail() {
	echo "ERROR: $1" >&2
	exit 1
}

PREFIX="$HOME/.local"

while [ $# -gt 0 ]; do
	case "$1" in
		--prefix)
			[ $# -gt 1 ] || { usage >&2; exit 2; }
			PREFIX=$2
			shift 2
			;;

		--help) usage; exit 0 ;;
		*) usage >&2; exit 2 ;;
	esac
done

[ -n "$PREFIX" ] || fail "The folder of --prefix is empty."

PACKAGE=$(cd "$(dirname "$0")" && pwd)

mkdir -p "$PREFIX/bin"
PREFIX=$(cd "$PREFIX" && pwd)
TARGET="$PREFIX/bin/Solar2D"
LINE_BREAK='
'

case "$PREFIX" in
	*"$LINE_BREAK"*) fail "The name of $PREFIX has a line break." ;;
esac

if [ -L "$TARGET" ] || { [ -e "$TARGET" ] && [ ! -d "$TARGET" ]; }; then
	fail "$TARGET exists and is not a folder."
fi

OLD_LIST="$TARGET/installed-files.txt"

if [ -d "$TARGET" ] && [ ! -f "$OLD_LIST" ] && [ -n "$(ls -A "$TARGET")" ]; then
	fail "$TARGET has files that this script did not put there. Move them away, or give another folder with --prefix."
fi

# The copy is complete before the earlier installation goes.
STAGE=$(mktemp -d "$PREFIX/bin/.Solar2D.XXXXXX")
trap 'rm -rf "$STAGE"' EXIT
trap 'exit 1' HUP INT TERM

cp -R "$PACKAGE/bin/Solar2D" "$STAGE/Solar2D"
cp "$PACKAGE/uninstall.sh" "$STAGE/Solar2D/uninstall.sh"
(cd "$STAGE" && find Solar2D ! -type d | sed "s|^|bin/|" > "$STAGE/files")
(cd "$PACKAGE" && find share ! -type d ! -name "*.in" >> "$STAGE/files")
echo "share/applications/solar2d-simulator.desktop" >> "$STAGE/files"
echo "bin/Solar2D/installed-files.txt" >> "$STAGE/files"
mv "$STAGE/files" "$STAGE/Solar2D/installed-files.txt"

if [ -f "$OLD_LIST" ]; then
	grep -vxFf "$OLD_LIST" "$STAGE/Solar2D/installed-files.txt" > "$STAGE/new-files" || true
else
	cp "$STAGE/Solar2D/installed-files.txt" "$STAGE/new-files"
fi

while IFS= read -r file; do
	if [ -e "$PREFIX/$file" ] || [ -L "$PREFIX/$file" ]; then
		fail "$PREFIX/$file is a file that this script did not put there. Move it away first."
	fi
done < "$STAGE/new-files"

if [ -f "$OLD_LIST" ]; then
	sh "$PACKAGE/uninstall.sh" --prefix "$PREFIX" --quiet
fi

if [ -e "$TARGET" ]; then
	cp -R "$STAGE/Solar2D/." "$TARGET/"
else
	mv "$STAGE/Solar2D" "$TARGET"
fi

(cd "$PACKAGE" && find share -type f ! -name "*.in") | while IFS= read -r file; do
	mkdir -p "$(dirname "$PREFIX/$file")"
	cp "$PACKAGE/$file" "$PREFIX/$file"
done

# Quoting puts a backslash before these characters, a string value doubles each backslash, and the last sed is for its own replacement.
ENTRY=share/applications/solar2d-simulator.desktop
SIMULATOR=$(printf "%s" "$TARGET/Solar2DSimulator" | sed -e 's/[\\"`$]/\\&/g' -e 's/\\/\\\\/g' -e 's/%/%%/g' -e 's/[\\&|]/\\&/g')

# GLib looks for the program before it turns %% into %, so the path must not come first.
case "$TARGET" in
	*%*) LAUNCHER="env " ;;
	*) LAUNCHER= ;;
esac

mkdir -p "$PREFIX/share/applications"
sed "s|\"@SIMULATOR@\"|$LAUNCHER\"$SIMULATOR\"|" "$PACKAGE/$ENTRY.in" > "$PREFIX/$ENTRY"

if command -v update-desktop-database > /dev/null; then
	update-desktop-database -q "$PREFIX/share/applications" || echo "WARNING: The application menu was not updated." >&2
fi

echo "Solar2D is installed in $TARGET"
