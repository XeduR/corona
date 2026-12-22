#!/bin/bash
set -euo pipefail

# Builds the Simulator as root in the container image of a distribution, with its own compiler and the packages of setup_dev.sh.

cd "$(dirname "$0")/../.."

# The images leave out what an installed system has: the package lists of pacman, and the dnf command that setup_dev.sh uses.
if command -v pacman > /dev/null; then
	pacman -Syu --noconfirm
elif command -v dnf > /dev/null; then
	dnf install -y dnf5-plugins
fi

bash platform/linux/setup_dev.sh --yes
bash platform/linux/get_cef.sh

c++ --version
cmake -S . -B build -G Ninja
cmake --build build
