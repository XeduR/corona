#!/bin/bash -ex

./build_template.sh -nc "$@"

APP_PATH=$(osascript -e 'tell application "System Events" to POSIX path of (file of process "Solar2D Simulator" as alias)' 2>/dev/null || true)

if [ -z "$APP_PATH" ]
then
	APP_PATH="$(readlink ~/Library/Application\ Support/Solar2D/Native)../Solar2D Simulator.app"
fi

cp ../webtemplate.zip "$APP_PATH/Contents/Resources/webtemplate.zip"

