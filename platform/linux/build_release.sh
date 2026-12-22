#!/bin/bash
set -e

usage() {
	cat <<TEXT
Usage: $0 [--sysroot FOLDER] [--jobs N] BUILD_FOLDER [CMAKE_ARGUMENT...]

Builds the Simulator, Solar2DBuilder and the template of Linux apps for every x86-64 system with glibc 2.31 or newer.
Run it in the container image of the Steam Runtime sniper SDK, or give the folder of an unpacked SDK.
The SDK has no headers of libevent: install its package libevent-dev in it, or give the CMake argument -DLIVE_SERVER=OFF.
BUILD_NUMBER and YEAR in the environment set the version. package_release.py makes the package from the build folder.

  --sysroot FOLDER  the unpacked SDK
  --jobs N          compilers that run at the same time (default: one per processor)
TEXT
}

SOURCE_FOLDER=$(cd "$(dirname "$0")/../.." && pwd)
SYSROOT=
JOBS=$(nproc)

while [ $# -gt 0 ]; do
	case "$1" in
		--sysroot | --jobs) [ $# -gt 1 ] || { usage >&2; exit 2; } ;;
	esac

	case "$1" in
		--sysroot) SYSROOT=$(cd "$2" && pwd); shift 2 ;;
		--jobs) JOBS=$2; shift 2 ;;
		--help) usage; exit 0 ;;
		-*) usage >&2; exit 2 ;;
		*) break ;;
	esac
done

if [ $# -eq 0 ]; then
	usage >&2
	exit 2
fi

mkdir -p "$1"
BUILD_FOLDER=$(cd "$1" && pwd)
shift

ARGUMENTS=("-DCMAKE_TOOLCHAIN_FILE=$SOURCE_FOLDER/platform/linux/CMakeReleaseToolchain.cmake" -DCMAKE_BUILD_TYPE=Release)

if [ -n "$SYSROOT" ]; then
	LIBRARIES=usr/lib/x86_64-linux-gnu
	LINKS="$BUILD_FOLDER/sysroot-links"
	mkdir -p "$LINKS/$LIBRARIES"

	# The SDK's absolute links lead into the running system when the SDK is a folder.
	for link in "$SYSROOT/$LIBRARIES"/*.so; do
		target=$(readlink "$link" || true)

		case "$target" in
			/*) ln -sfn "$SYSROOT$target" "$LINKS/$LIBRARIES/$(basename "$link")" ;;
		esac
	done

	cat > "$LINKS/$LIBRARIES/libc.so" <<TEXT
OUTPUT_FORMAT(elf64-x86-64)
GROUP ( =/lib/x86_64-linux-gnu/libc.so.6 =/$LIBRARIES/libc_nonshared.a AS_NEEDED ( =/lib/x86_64-linux-gnu/ld-linux-x86-64.so.2 ) )
TEXT

	ARGUMENTS+=("-DSNIPER_SYSROOT=$SYSROOT" "-DSNIPER_LINKS=$LINKS")
fi

cmake -S "$SOURCE_FOLDER" -B "$BUILD_FOLDER" -G Ninja "${ARGUMENTS[@]}" "$@"
cmake --build "$BUILD_FOLDER" -j "$JOBS"
