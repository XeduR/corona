#!/bin/bash

set -e

# See https://sites.google.com/a/anscamobile.com/dev/home/corona-specs/init-lua

path=$(dirname "$0")

# Save optional module name
if [ "$1" == "-m" ]
then
	MODULE_NAME="$2"
	shift 2
else
	MODULE_NAME=""
fi

# A plugin file gets a CoronaPluginLuaLoad_*() function in place of a luaload_*() function
if [ "$1" == "-p" ]
then
	IS_PLUGIN=1
	shift
else
	IS_PLUGIN=
fi

if [ -z "$1" -o -z "$2" ]
then
        echo "USAGE: $0 [-m modulename] [-p] file.lua dstDir"
        exit 0
fi

SRC_DIR=$(dirname "$1")
SRCFILE=$(basename "$1")

# Remove extension
SRCNAME=$(basename -s .lua "$SRCFILE")

DST_DIR="$2"

case "$BUILD_CONFIG" in
	RELEASE)
		LUA_BUILD_TYPE=RELEASE
		;;
	*)
		LUA_BUILD_TYPE=DEBUG
		;;
esac

# The build runs a copy of this script outside the source tree and names the root itself
path=${CORONA_ROOT:-"$path/../.."}

# Canonicalize paths
pushd "$path" > /dev/null
dir=$(pwd)
path=$dir
popd > /dev/null

pushd "$SRC_DIR" > /dev/null
dir=$(pwd)
SRC_DIR=$dir
popd > /dev/null

pushd "$DST_DIR" > /dev/null
dir=$(pwd)
DST_DIR=$dir
popd > /dev/null

SRC_PATH="$SRC_DIR/$SRCFILE"

#if [[ $(uname -s) == Darwin ]];then
#    BIN_DIR=mac
#else 
#    BIN_DIR=linux
#fi
BIN_DIR="$3"

# On the file system of the output, so that the finished file moves into place in one step
TEMP_DIR=$(mktemp -d -p "$DST_DIR")
trap 'rm -r "$TEMP_DIR"' EXIT

echo "Compiling $SRC_PATH to $DST_DIR/$SRCNAME.cpp"
pushd "$path/bin" > /dev/null

LU_PATH=$TEMP_DIR/$SRCNAME.lu

"$BIN_DIR/lua" rcc.lua -c "$BIN_DIR" -O$LUA_BUILD_TYPE -o "$LU_PATH" "$SRC_PATH"

if [ -n "$IS_PLUGIN" ]
then
	LAST_CODE_LINE="^}$"
	"$BIN_DIR/lua" lua2c.lua "$LU_PATH" "$SRCNAME" "$TEMP_DIR/$SRCNAME.cpp"
else
	LAST_CODE_LINE="^} // namespace Rtt$"
	"$BIN_DIR/lua" -epackage.path="[[../external/loop-2.3-beta/lua/?.lua]]" ../external/loop-2.3-beta/lua/precompiler.constant.lua -d "$TEMP_DIR" -o "$SRCNAME" -l "$LU_PATH" -n -m "$MODULE_NAME" "$SRCNAME"
fi

popd > /dev/null

# The converters do not notice a failed write, such as on a full disk
if ! tail -n 5 "$TEMP_DIR/$SRCNAME.cpp" | grep -q "$LAST_CODE_LINE"
then
	echo "ERROR: $DST_DIR/$SRCNAME.cpp could not be written completely" >&2
	exit 1
fi

mv "$TEMP_DIR/$SRCNAME.cpp" "$DST_DIR/$SRCNAME.cpp"
