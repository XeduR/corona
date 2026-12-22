#!/bin/sh

# Downloads the version of the Chromium Embedded Framework (CEF) that shows the web views of the Linux Simulator and apps.
# Usage: get_cef.sh [folder]
# CMake looks for it in "cef" beside this script, which is the default folder, and in the one given with -DCEF_ROOT=<folder>.

set -e

VERSION="156.0.35+gee5e2fa+chromium-156.0.8078.149"
SHA256="97cfc0203daef493db706a177155d45ff086f6f34c6cf7dda9869c11f8cae663"
ARCHIVE="cef_binary_${VERSION}_linux64_minimal.tar.xz"
SERVER="https://cef-builds.spotifycdn.com"

SCRIPT_FOLDER=$(cd "$(dirname "$0")" && pwd)
FOLDER=${1:-"$SCRIPT_FOLDER/cef"}

# The download goes beside the folder, and a slash at the end would put it inside.
while [ "$FOLDER" != "${FOLDER%/}" ]; do
	FOLDER=${FOLDER%/}
done

if [ -z "$FOLDER" ]; then
	echo "ERROR: CEF needs a folder of its own." >&2
	exit 1
fi

VERSION_FILE="$FOLDER/include/cef_version.h"

if grep -qF "\"$VERSION\"" "$VERSION_FILE" 2>/dev/null; then
	echo "CEF $VERSION is already in $FOLDER"
	exit 0
fi

if [ -d "$FOLDER" ] && [ ! -e "$VERSION_FILE" ] && [ -n "$(ls -A "$FOLDER")" ]; then
	echo "ERROR: $FOLDER exists and holds something else than CEF." >&2
	exit 1
fi

mkdir -p "$(dirname "$FOLDER")"
PARTIAL_FOLDER=$(mktemp -d "$FOLDER.XXXXXX")

clean_up() {
	# The old version goes back when the script ends before the new one is in place.
	if [ -e "$PARTIAL_FOLDER/old" ] && [ ! -e "$FOLDER" ]; then
		mv "$PARTIAL_FOLDER/old" "$FOLDER"
	fi

	rm -rf "$PARTIAL_FOLDER"
}

trap clean_up EXIT
trap 'exit 1' HUP INT TERM

# The server only knows the escaped form of the plus signs.
URL="$SERVER/$(echo "$ARCHIVE" | sed 's/+/%2B/g')"

echo "Downloading $ARCHIVE"
curl --fail --silent --show-error --location --retry 3 --output "$PARTIAL_FOLDER/$ARCHIVE" "$URL"
echo "$SHA256  $PARTIAL_FOLDER/$ARCHIVE" | sha256sum --check --quiet

echo "Unpacking to $FOLDER"
mkdir "$PARTIAL_FOLDER/cef"
tar -xf "$PARTIAL_FOLDER/$ARCHIVE" -C "$PARTIAL_FOLDER/cef" --strip-components=1

if [ -e "$FOLDER" ]; then
	mv "$FOLDER" "$PARTIAL_FOLDER/old"
fi

mv "$PARTIAL_FOLDER/cef" "$FOLDER"
