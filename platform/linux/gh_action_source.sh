#!/bin/bash
set -euo pipefail

# Writes the version of the build into the source, and the source without its git data to output/corona.tgz. BUILD_NUMBER, YEAR, MONTH and DAY come from daily_env.sh.

cd "$(dirname "$0")/../.."

VERSION_FILE="librtt/Core/Rtt_Version.h"

set_version() {
	sed -i -E "s/^#define[[:space:]]+$1[[:space:]].*$/#define $1 $2/" "$VERSION_FILE"

	if ! grep -qx "#define $1 $2" "$VERSION_FILE"; then
		echo "ERROR: $VERSION_FILE has no $1 to set." >&2
		exit 1
	fi
}

set_version Rtt_BUILD_REVISION "$BUILD_NUMBER"
set_version Rtt_BUILD_YEAR "$YEAR"
set_version Rtt_BUILD_MONTH "$MONTH"
set_version Rtt_BUILD_DAY "$DAY"

rm -rf output
mkdir output
tar -czf output/corona.tgz --exclude=.git --exclude=./output .
