#!/bin/bash
set -euo pipefail

# Writes the template and the engine library of Android apps to output/CoronaNative.tar.gz, which gh_action_templates.sh unpacks.
# JAVA_HOME is a JDK 17, and ANDROID_HOME an Android SDK with accepted licences. Gradle downloads what the SDK lacks.

cd "$(dirname "$0")/../.."

NATIVE_FOLDER="CoronaEnterprise/Corona"

rm -rf output "$NATIVE_FOLDER/android"
mkdir output

(cd platform/android && bash ./gradlew installAppTemplateAndAARToSim -PcoronaNativeOutputDir="$PWD/../../$NATIVE_FOLDER" --console=plain)

tar -czvf output/CoronaNative.tar.gz "$NATIVE_FOLDER/android/resource/android-template.zip" "$NATIVE_FOLDER/android/lib/gradle/Corona.aar"
