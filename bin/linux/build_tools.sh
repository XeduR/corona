#!/bin/bash

# Rebuilds the statically linked lua, luac and car in this directory from the engine sources.

set -euo pipefail

BIN_DIR=$(cd "$(dirname "$0")" && pwd)
ROOT_DIR=$(cd "$BIN_DIR/../.." && pwd)

CC=${CC:-gcc}
CXX=${CXX:-g++}

BUILD_DIR=$(mktemp -d)
trap 'rm -rf "$BUILD_DIR"' EXIT

# Relative source paths and no build id keep the bytes the same wherever the tree and the temp directory are.
cd "$ROOT_DIR"
COMPILE_FLAGS=(-O2 -DNDEBUG)
LINK_FLAGS=(-static -s -Wl,--build-id=none)

# -----------------------------------------------------------------------------

LUA_DIR=external/lua-5.1.3/src

LUA_CORE=(
	lapi lcode ldebug ldo ldump lfunc lgc llex lmem lobject lopcodes lparser lstate lstring ltable ltm lundump lvm lzio
	lauxlib lbaselib ldblib liolib lmathlib loslib ltablib lstrlib loadlib linit
)

LUA_OBJECTS=()

for name in "${LUA_CORE[@]}" lua luac print
do
	# LUA_USE_POSIX leaves out readline and dlopen, which a static binary cannot use.
	"$CC" "${COMPILE_FLAGS[@]}" -DLUA_USE_POSIX -I"$LUA_DIR" -c "$LUA_DIR/$name.c" -o "$BUILD_DIR/$name.o"
done

for name in "${LUA_CORE[@]}"
do
	LUA_OBJECTS+=("$BUILD_DIR/$name.o")
done

"$CC" "${LINK_FLAGS[@]}" -o "$BUILD_DIR/lua" "$BUILD_DIR/lua.o" "${LUA_OBJECTS[@]}" -lm
"$CC" "${LINK_FLAGS[@]}" -o "$BUILD_DIR/luac" "$BUILD_DIR/luac.o" "$BUILD_DIR/print.o" "${LUA_OBJECTS[@]}" -lm

# -----------------------------------------------------------------------------

# The sources of platform/windows/Corona.Archiver; main.cpp includes Rtt_Car.cpp.
CAR_SOURCES=(
	librtt/Core/Rtt_Allocator.cpp
	librtt/Core/Rtt_Assert.c
	librtt/Core/Rtt_FileSystem.cpp
	librtt/Core/Rtt_Fixed.c
	librtt/Core/Rtt_Math.c
	librtt/Core/Rtt_String.cpp
	librtt/Rtt_Archive.cpp
	tools/car/main.cpp
)

CAR_OBJECTS=()

for source in "${CAR_SOURCES[@]}"
do
	case "$source" in
		*.cpp) compiler=$CXX ;;
		*) compiler=$CC ;;
	esac

	object=$BUILD_DIR/$(basename "$source").o
	"$compiler" "${COMPILE_FLAGS[@]}" -DRtt_LINUX_ENV -DRtt_NO_ARCHIVE -Ilibrtt -Ilibrtt/Core -I"$LUA_DIR" -c "$source" -o "$object"
	CAR_OBJECTS+=("$object")
done

"$CXX" "${LINK_FLAGS[@]}" -o "$BUILD_DIR/car" "${CAR_OBJECTS[@]}"

# -----------------------------------------------------------------------------

install -m 755 "$BUILD_DIR/lua" "$BUILD_DIR/luac" "$BUILD_DIR/car" "$BIN_DIR"
