#!/bin/bash
set -euo pipefail

# Makes the Linux package and the AppImage from the build folder of gh_action_build.sh and the templates of the other jobs, and writes them to output.
# Runs where gh_action_build.sh ran: in the same image or with the same SYSROOT, and in the same folder, whose name is in the build folder.

cd "$(dirname "$0")/../.."

TEMPLATES=(linuxtemplate_x64.tgz webtemplate.zip)
SMOKE_TEST_PLATFORMS=(linux html5)

if [ -z "${SKIP_WIN32_TEMPLATE:-}" ]; then
	TEMPLATES+=(AppTemplates/Win32/Template.zip)
	SMOKE_TEST_PLATFORMS+=(win32)
fi

source platform/linux/gh_action_sdk.sh
bash platform/linux/gh_action_templates.sh

rm -rf build output package-check Solar2D.AppDir
tar -xf Linux-Build/build.tar

# CMake copies the templates when it configures, so nothing is compiled again.
cmake -S . -B build
python3 platform/linux/package_release.py build "${SYSROOT_ARGUMENTS[@]}" --out output --appdir Solar2D.AppDir

mkdir package-check
tar -xzf output/Solar2D-Linux-*-x64.tgz -C package-check --strip-components=1

for file in "${TEMPLATES[@]}" Native/Corona/android/resource/android-template.zip Native/Corona/android/lib/gradle/Corona.aar webview/Solar2DWebView SampleCode; do
	if [ ! -s "package-check/bin/Solar2D/Resources/$file" ]; then
		echo "ERROR: The package has no Resources/$file." >&2
		exit 1
	fi
done

bash platform/linux/gh_action_smoke_test.sh package-check/bin/Solar2D/Solar2DSimulator "${SMOKE_TEST_PLATFORMS[@]}"

APPIMAGE="output/Solar2D-Linux-$(cat build/version.txt)-x64.AppImage"
bash platform/linux/gh_action_appimage.sh Solar2D.AppDir "$APPIMAGE"
APPIMAGE_EXTRACT_AND_RUN=1 bash platform/linux/gh_action_smoke_test.sh "$APPIMAGE"
rm -rf package-check Solar2D.AppDir
