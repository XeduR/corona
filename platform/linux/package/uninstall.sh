#!/bin/sh
set -eu

usage() {
	cat <<TEXT
Usage: $0 [--prefix FOLDER]

Removes the Solar2D Simulator that install.sh put into FOLDER/bin/Solar2D, and keeps files that were added to it later.
FOLDER is the one this script is installed in, or ~/.local.
TEXT
}

fail() {
	echo "ERROR: $1" >&2
	exit 1
}

SCRIPT_FOLDER=$(cd "$(dirname "$0")" && pwd)
PREFIX="$HOME/.local"
IS_QUIET=

if [ -f "$SCRIPT_FOLDER/installed-files.txt" ]; then
	PREFIX=$(cd "$SCRIPT_FOLDER/../.." && pwd)
fi

while [ $# -gt 0 ]; do
	case "$1" in
		--prefix)
			[ $# -gt 1 ] || { usage >&2; exit 2; }
			PREFIX=$2
			shift 2
			;;

		--quiet) IS_QUIET=1; shift ;;
		--help) usage; exit 0 ;;
		*) usage >&2; exit 2 ;;
	esac
done

TARGET="$PREFIX/bin/Solar2D"
[ -f "$TARGET/installed-files.txt" ] || fail "install.sh has not installed Solar2D in $TARGET."

# The list is one of the files that go.
FILES=$(cat "$TARGET/installed-files.txt")

printf "%s\n" "$FILES" | while IFS= read -r file; do
	case "$file" in
		*/../*) fail "$TARGET/installed-files.txt names a file outside the installation: $file" ;;
		bin/Solar2D/* | share/*) rm -f "$PREFIX/$file" ;;
		*) fail "$TARGET/installed-files.txt names a file outside the installation: $file" ;;
	esac
done

find "$TARGET" -depth -type d | while IFS= read -r folder; do
	rmdir "$folder" 2> /dev/null || true
done

if command -v update-desktop-database > /dev/null && [ -d "$PREFIX/share/applications" ]; then
	update-desktop-database -q "$PREFIX/share/applications" || echo "WARNING: The application menu was not updated." >&2
fi

if [ -n "$IS_QUIET" ]; then
	exit 0
fi

if [ -d "$TARGET" ]; then
	echo "Solar2D is removed. $TARGET still has files that install.sh did not put there."
else
	echo "Solar2D is removed from $PREFIX"
fi
