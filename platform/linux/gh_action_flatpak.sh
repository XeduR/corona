#!/bin/bash
set -euo pipefail

# Writes solar2d.flatpak from the source tree and the artifacts of the other jobs, on an Ubuntu runner.

cd "$(dirname "$0")/../.."

APP_ID="com.solar2d.simulator"
FLATHUB="https://flathub.org/repo/flathub.flatpakrepo"
SMOKE_TEST_PLATFORMS=(linux html5)

if [ -z "${SKIP_WIN32_TEMPLATE:-}" ]; then
	SMOKE_TEST_PLATFORMS+=(win32)
fi

sudo apt-get update
sudo apt-get install -y flatpak flatpak-builder dbus xvfb

# Flatpak needs user namespaces, which Ubuntu 24.04 and later keep from programs without an AppArmor profile.
if [ -e /proc/sys/kernel/apparmor_restrict_unprivileged_userns ]; then
	sudo sysctl -w kernel.apparmor_restrict_unprivileged_userns=0
fi

bash platform/linux/gh_action_templates.sh

rm -rf flatpak-build solar2d.flatpak
mkdir flatpak-build
cp platform/linux/flatpak/$APP_ID.yml flatpak-build/
cp Linux-Template/linuxtemplate_x64.tgz flatpak-build/
tar -xf Linux-Build/build.tar -C flatpak-build --strip-components=2 build/Resources/webview
sed -i -e "s|'2100'|'${YEAR:-2100}'|" -e "s|'9999'|'${BUILD_NUMBER:-9999}'|" flatpak-build/$APP_ID.yml

flatpak remote-add --user --if-not-exists flathub "$FLATHUB"
flatpak-builder --user --install-deps-from=flathub --state-dir=flatpak-build/state --repo=flatpak-build/repo flatpak-build/app flatpak-build/$APP_ID.yml
flatpak build-bundle --runtime-repo="$FLATHUB" flatpak-build/repo flatpak-build/solar2d.flatpak $APP_ID

flatpak install --user --noninteractive ./flatpak-build/solar2d.flatpak

# Android builds need this JDK, and Corona Live Server loads the client library of Avahi from the runtime.
flatpak run --command=/bin/sh $APP_ID -c '"$JAVA_HOME/bin/javac" -version'
flatpak run --command=python3 $APP_ID -c 'import ctypes; ctypes.CDLL("libavahi-client.so.3")'

xvfb-run -a -s "-screen 0 1280x960x24" dbus-run-session -- flatpak run --command=/bin/bash $APP_ID platform/linux/gh_action_smoke_test.sh /app/bin/Solar2D/Solar2DSimulator "${SMOKE_TEST_PLATFORMS[@]}"
mv flatpak-build/solar2d.flatpak .
