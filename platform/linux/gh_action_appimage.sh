#!/bin/bash
set -euo pipefail

usage() {
	cat <<TEXT
Usage: $0 APPDIR APPIMAGE

Makes the file APPIMAGE from the folder that package_release.py writes with --appdir.
Downloads appimagetool, and the runtime that starts the AppImage, by version and checksum.
TEXT
}

if [ "${1:-}" = "--help" ]; then
	usage
	exit 0
fi

if [ $# -ne 2 ]; then
	usage >&2
	exit 2
fi

TOOL_URL="https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage"
TOOL_SHA256="ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0"
RUNTIME_URL="https://github.com/AppImage/type2-runtime/releases/download/20251108/runtime-x86_64"
RUNTIME_SHA256="2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d"

WORK_FOLDER=$(mktemp -d)
trap 'rm -rf "$WORK_FOLDER"' EXIT

download() {
	echo "Downloading $1"
	curl --fail --silent --show-error --location --retry 3 --output "$3" "$1"
	echo "$2  $3" | sha256sum --check --quiet
}

download "$TOOL_URL" "$TOOL_SHA256" "$WORK_FOLDER/appimagetool"
download "$RUNTIME_URL" "$RUNTIME_SHA256" "$WORK_FOLDER/runtime"
chmod +x "$WORK_FOLDER/appimagetool"

# Containers have no FUSE, and the Android template has libraries of other processors, which hide the one of the programs.
APPIMAGE_EXTRACT_AND_RUN=1 ARCH=x86_64 "$WORK_FOLDER/appimagetool" --no-appstream --runtime-file "$WORK_FOLDER/runtime" "$1" "$2"
