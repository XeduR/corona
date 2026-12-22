#!/bin/bash
set -euo pipefail

usage() {
	cat <<TEXT
Usage: $0 SIMULATOR [PLATFORM...]

Runs a small project in the Simulator, and builds it for each PLATFORM with the Solar2DBuilder beside the Simulator.
PLATFORM is linux, html5 or win32. The Linux app is also run. Without a display, the programs get one from xvfb-run.
TEXT
}

case "${1:-}" in
	--help) usage; exit 0 ;;
	"") usage >&2; exit 2 ;;
esac

PROJECT=$(cd "$(dirname "$0")/smoke-test" && pwd)
SIMULATOR=$(realpath "$1")
BUILDER="$(dirname "$SIMULATOR")/Solar2DBuilder"
shift

# The folder is beside the caller's files, because a Flatpak has a /tmp of its own.
WORK_FOLDER=$(mktemp -d "$PWD/smoke-test.XXXXXX")
trap 'rm -rf "$WORK_FOLDER"' EXIT

export HOME="$WORK_FOLDER/home"
export ALSOFT_DRIVERS=null
mkdir "$HOME"

fail() {
	echo "ERROR: $1" >&2
	exit 1
}

run_project() {
	local name=$1
	local output="$WORK_FOLDER/output.txt"
	local display=()
	shift

	if [ -z "${DISPLAY:-}" ]; then
		display=(xvfb-run -a -s "-screen 0 1280x960x24")
	fi

	echo "Running $name"

	if ! timeout --kill-after=10 120 "${display[@]}" "$@" > "$output" 2>&1 || ! grep -q "SMOKE TEST PASSED" "$output"; then
		cat "$output" >&2
		fail "$name did not run the project."
	fi
}

run_project "the Simulator" "$SIMULATOR" -no-console -allowluaexit "$PROJECT"

for platform in "$@"; do
	OUTPUT_FOLDER="$WORK_FOLDER/$platform"
	mkdir "$OUTPUT_FOLDER"

	cat > "$WORK_FOLDER/$platform.json" <<TEXT
{
	"platform": "$platform",
	"appName": "SmokeTest",
	"appVersion": "1.0",
	"projectPath": "$PROJECT",
	"dstPath": "$OUTPUT_FOLDER",
	"exeFileName": "SmokeTest",
	"versionString": "1.0"
}
TEXT

	echo "Building the app for $platform"
	timeout --kill-after=10 300 "$BUILDER" build "$WORK_FOLDER/$platform.json" || fail "Solar2DBuilder did not build the app for $platform."

	case "$platform" in
		linux) PROGRAM="SmokeTest" ;;
		html5) PROGRAM="index.html" ;;
		win32) PROGRAM="SmokeTest.exe" ;;
		*) fail "There is no smoke test for $platform." ;;
	esac

	PROGRAM=$(find "$OUTPUT_FOLDER" -type f -name "$PROGRAM" -size +0 | head -n 1)
	[ -n "$PROGRAM" ] || fail "The app for $platform has no program."

	if [ "$platform" = "linux" ]; then
		run_project "the Linux app" "$PROGRAM"
	fi
done

echo "The smoke test passed."
