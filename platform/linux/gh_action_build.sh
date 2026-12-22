#!/bin/bash
set -euo pipefail

# Writes the template of Linux apps to output/template, and the build folder, from which gh_action_package.sh makes the package, to output/build.

cd "$(dirname "$0")/../.."

source platform/linux/gh_action_sdk.sh

bash platform/linux/get_cef.sh
bash platform/linux/build_release.sh "${SYSROOT_ARGUMENTS[@]}" build

# package_release.py also adds the libraries that Linux apps need to their template.
rm -rf output package-check
python3 platform/linux/package_release.py build "${SYSROOT_ARGUMENTS[@]}" --out package-check
tar -xzf package-check/Solar2D-Linux-*-x64.tgz -C package-check --strip-components=1
bash platform/linux/gh_action_smoke_test.sh package-check/bin/Solar2D/Solar2DSimulator linux

mkdir -p output/template output/build
cp -v package-check/bin/Solar2D/Resources/linuxtemplate_x64.tgz output/template/
tar -cf output/build/build.tar --exclude="*.o" --exclude="*.a" build
rm -rf package-check
