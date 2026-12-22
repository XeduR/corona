#!/bin/bash
set -euo pipefail

# Puts the templates that other jobs made where CMakeResources.txt looks for them. The folders have the names of the artifacts.

cd "$(dirname "$0")/../.."

cp -v Webtemplate/webtemplate.zip platform/resources/webtemplate.zip
cp -v Win32-Template/Template.zip platform/resources/win32template.zip
tar -xvzf Native/CoronaNative.tar.gz CoronaEnterprise/Corona/android/resource/android-template.zip CoronaEnterprise/Corona/android/lib/gradle/Corona.aar

rm -rf docs/SampleCode/.git docs/SampleCode/.gitignore
