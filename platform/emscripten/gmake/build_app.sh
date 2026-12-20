#!/bin/sh

path=$(dirname "$0")
CORONA_PROJECT_DIR=$1
OUTPUT_HTML=$2
CONFIG=$3
BIN_DIR=$path/../../../bin/mac

# -----------------------------------------------------------------------------

#
# Prints usage
# 
usage() {
	echo ""
	echo "USAGE: $0 CORONA_PROJECT_DIR [OUTPUT_HTML [CONFIG]]"
	exit 255
}

#
# Checks exit value for error
# 
checkError() {
	if [ $? -ne 0 ]
	then
		echo "Exiting due to errors (above)"
		exit 233
	fi
}

#
# Prints a named Lua list of the remaining arguments as strings
#
printLuaList() {
	printf '\n\t%s = {\n' "$1"
	shift

	for item in "$@"
	do
		printf '\t\t"%s",\n' "$item"
	done

	printf '\t},\n'
}

#
# Prints the link kit manifest that the app build reads
#
printLinkKitManifest() {
	printf 'return {\n'
	printf '\tversion = %s,\n' "$LINK_KIT_VERSION"
	printf '\temscripten = "%s",\n' "$EMSCRIPTEN_VERSION"
	printf '\tconfig = "%s",\n' "$CONFIG"
	printLuaList libraries $ENGINE_LIBRARIES
	printLuaList jsLibraries $ENGINE_JS_LIBRARIES
	printLuaList cacheFiles $EMSCRIPTEN_CACHE_FILES
	printf '\n\tlinkArguments = "%s",\n' "$LINK_ARGUMENTS_FILE"
	printf '}\n'
}

# -----------------------------------------------------------------------------

if [ ! -d "$CORONA_PROJECT_DIR" ]
then
	usage
fi

# -----------------------------------------------------------------------------

# 
# Canonicalize relative paths to absolute paths
# 
pushd $path > /dev/null
dir=`pwd`
path=$dir
popd > /dev/null

pushd $CORONA_PROJECT_DIR > /dev/null
dir=`pwd`
CORONA_PROJECT_DIR=$dir
popd > /dev/null

# -----------------------------------------------------------------------------

echo "Using following settings:"

if which emcc >/dev/null; then
    echo "\t Emscripten path = '$(dirname "$(which emcc)")'"
else
	echo "\t ERROR: Unable to find EMSCRIPTEN_ROOT."
	exit 200
fi

if [ -z "$CONFIG" ]
then
	CONFIG=Debug
fi
echo "\t Configuration = '$CONFIG'"

CC_FLAGS=-g
LUA2C_CONFIGURATION="DEBUG"
if [ "$CONFIG" = "Release" ]
then
	CC_FLAGS=-O2
	LUA2C_CONFIGURATION="RELEASE"
fi
echo "\t CC flags = '$CC_FLAGS'"

# Link order of the engine libraries and JavaScript libraries, shared by the link and the link kit
ENGINE_LIBRARIES="libratatouille.a librtt.a libBox2D.a liblua.a libpng.a libjpeg.a libz.a liblfs.a liblpeg.a libRenderer.a"
ENGINE_JS_LIBRARIES="Rtt_PlatformWebAudioPlayer.js Rtt_EmscriptenPlatform.js Rtt_EmscriptenVideo.js"

# Emscripten cache files the ports in link_arguments.rsp need: the library and the marker that the port is fetched
EMSCRIPTEN_CACHE_FILES="sysroot/lib/wasm32-emscripten/libSDL2.a ports/sdl2/.emscripten_url"

LINK_ARGUMENTS_FILE=link_arguments.rsp

# Raised when the link kit format changes in a way an older app build cannot read
LINK_KIT_VERSION=1

if [ -z "$OUTPUT_HTML" ]
then
	OUTPUT_HTML=a.html
fi
echo "\t Output = '$OUTPUT_HTML'"

# Create output directory
mkdir -p `dirname "$OUTPUT_HTML"`

if [ -z "$TMP_DIR" ]
then
	TMP_DIR=`mktemp -d /tmp/CoronaWeb-XXXXXXXX`
	checkError
fi
echo "\t Tmp dir = '$TMP_DIR'"

# -----------------------------------------------------------------------------

pushd $path > /dev/null

	echo " "
	echo "Building Corona libraries:"

	echo '\t' make AR=emar CC=emcc CXX=em++ verbose=1 config="$CONFIG" CXXFLAGS="-s USE_SDL=2"
	make AR=emar CC=emcc CXX=em++ verbose=1 config="$CONFIG" CXXFLAGS="-s USE_SDL=2 -I\"$path/hack_includes\""
	checkError

	echo " "
	echo "Copying project files:"
	BIN_DIR=$path/../../../bin/mac
	echo '\t' "$BIN_DIR/CopyResources.sh" $CONFIG "$CORONA_PROJECT_DIR" "$TMP_DIR" "$BIN_DIR"
	"$BIN_DIR/CopyResources.sh" $CONFIG "$CORONA_PROJECT_DIR" "$TMP_DIR" --preserve "$BIN_DIR"
	checkError

	if [[ -n $(find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu") ]]
	then
		echo " "
		echo "Generate resource.car:"
		find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" | "$path"/../../../bin/mac/car -f - "$TMP_DIR/resource.car"
		checkError
		find "$TMP_DIR" -mindepth 1 -maxdepth 1 -iname "*.lu" -print0 | xargs -0 rm -f 
		checkError
	else
		echo "Skipping .car"
	fi

	echo " "
	echo "Building HTML:"

	LIBRARY_PATHS=""
	for library in $ENGINE_LIBRARIES
	do
		LIBRARY_PATHS="$LIBRARY_PATHS obj/$CONFIG/$library"
	done

	JS_LIBRARY_ARGUMENTS=""
	for jsLibrary in $ENGINE_JS_LIBRARIES
	do
		JS_LIBRARY_ARGUMENTS="$JS_LIBRARY_ARGUMENTS --js-library ../$jsLibrary"
	done

	echo '\t' emcc $LIBRARY_PATHS $CC_FLAGS @"$path/$LINK_ARGUMENTS_FILE" $JS_LIBRARY_ARGUMENTS --preload-file "$TMP_DIR"@/ -o "$OUTPUT_HTML"
	emcc $LIBRARY_PATHS $CC_FLAGS @"$path/$LINK_ARGUMENTS_FILE" $JS_LIBRARY_ARGUMENTS --preload-file "$TMP_DIR"@/ -o "$OUTPUT_HTML"
	checkError

	if [ -n "$LINK_KIT_DIR" ]
	then
		echo " "
		echo "Writing link kit:"
		echo '\t' "$LINK_KIT_DIR"

		mkdir -p "$LINK_KIT_DIR"
		checkError

		for library in $ENGINE_LIBRARIES
		do
			cp obj/"$CONFIG"/"$library" "$LINK_KIT_DIR/"
			checkError
		done

		for jsLibrary in $ENGINE_JS_LIBRARIES
		do
			cp ../"$jsLibrary" "$LINK_KIT_DIR/"
			checkError
		done

		cp "$path/$LINK_ARGUMENTS_FILE" "$LINK_KIT_DIR/"
		checkError

		EMSCRIPTEN_CACHE=$(em-config CACHE)
		checkError

		for cacheFile in $EMSCRIPTEN_CACHE_FILES
		do
			mkdir -p "$LINK_KIT_DIR/cache/$(dirname "$cacheFile")"
			checkError
			cp "$EMSCRIPTEN_CACHE/$cacheFile" "$LINK_KIT_DIR/cache/$cacheFile"
			checkError
		done

		EMSCRIPTEN_VERSION=$(emcc -dumpversion)
		checkError

		printLinkKitManifest > "$LINK_KIT_DIR/linkkit.lua"
		checkError
	fi


	echo "SUCCESS! Run with command:"
	echo '\t' emrun $OUTPUT_HTML
	
	# pushd `dirname "$OUTPUT_HTML"` > /dev/null
	# OUT_PATH=`pwd`
	# OUT_FILE=`basename "$OUTPUT_HTML"`
	# FULL_OUTPUT_PATH="$OUT_PATH/$OUT_FILE"
	# popd > /dev/null
	# echo '\t' "\"$EMSCRIPTEN_ROOT/emrun\" \"$FULL_OUTPUT_PATH\""

popd $path > /dev/null

