#!/bin/bash
set -euo pipefail

# Puts the templates that other jobs made where CMakeResources.txt looks for them. The folders have the names of the artifacts.
# With SKIP_WIN32_TEMPLATE set, this script, gh_action_package.sh and gh_action_flatpak.sh do without the template of Windows apps, which only a Windows job makes.

cd "$(dirname "$0")/../.."

cp -v Webtemplate/webtemplate.zip platform/resources/webtemplate.zip

if [ -z "${SKIP_WIN32_TEMPLATE:-}" ]; then
	cp -v Win32-Template/Template.zip platform/resources/win32template.zip
fi

tar -xvzf Native/CoronaNative.tar.gz CoronaEnterprise/Corona/android/resource/android-template.zip CoronaEnterprise/Corona/android/lib/gradle/Corona.aar

rm -rf docs/SampleCode/.git docs/SampleCode/.gitignore
