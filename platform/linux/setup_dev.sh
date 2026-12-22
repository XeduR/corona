#!/bin/bash
set -e

usage() {
	cat <<TEXT
Usage: $0 [--yes] [--print]

Installs the packages that a build of Solar2D from source needs.

  --yes    install without asking
  --print  print the commands and install nothing
TEXT
}

IS_CONFIRMED=
IS_PRINT_ONLY=

for argument in "$@"; do
	case "$argument" in
		--yes) IS_CONFIRMED=1 ;;
		--print) IS_PRINT_ONLY=1 ;;
		--help) usage; exit 0 ;;
		*) usage >&2; exit 2 ;;
	esac
done

APT_PACKAGES="build-essential cmake ninja-build pkg-config zlib1g-dev libgl-dev libopenal-dev libfreetype-dev libpng-dev libcurl4-openssl-dev libjpeg-dev libssl-dev libevent-dev libsdl2-dev libx11-dev libfontconfig-dev libharfbuzz-dev libfribidi-dev zip unzip xdg-utils"
PACMAN_PACKAGES="base-devel cmake ninja libglvnd openal freetype2 libpng curl libjpeg-turbo openssl libevent sdl2-compat libx11 fontconfig harfbuzz fribidi zip unzip xdg-utils"
DNF_PACKAGES="gcc gcc-c++ make cmake ninja-build pkgconf-pkg-config zlib-ng-compat-devel mesa-libGL-devel openal-soft-devel freetype-devel libpng-devel libcurl-devel libjpeg-turbo-devel openssl-devel libevent-devel sdl2-compat-devel libX11-devel fontconfig-devel harfbuzz-devel fribidi-devel tar zip unzip xdg-utils"
ZYPPER_PACKAGES="gcc-c++ make cmake ninja pkgconf-pkg-config zlib-devel Mesa-libGL-devel openal-soft-devel freetype2-devel libpng16-devel libcurl-devel libjpeg8-devel libopenssl-devel libevent-devel sdl2-compat-devel libX11-devel fontconfig-devel harfbuzz-devel fribidi-devel tar zip unzip xdg-utils"

# The download of CEF, and the libraries that its web views load
APT_WEB_PACKAGES="curl xz-utils libnss3 libatk-bridge2.0-0 libcups2 libxcomposite1 libxdamage1 libxrandr2 libgbm1 libpango-1.0-0 libcairo2 libxkbcommon0"
PACMAN_WEB_PACKAGES="xz nss at-spi2-core libcups libxcomposite libxdamage libxrandr mesa pango cairo alsa-lib libxkbcommon"
DNF_WEB_PACKAGES="curl xz nss at-spi2-atk cups-libs libXcomposite libXdamage libXrandr mesa-libgbm pango cairo alsa-lib libxkbcommon"
ZYPPER_WEB_PACKAGES="curl xz mozilla-nss libatk-bridge-2_0-0 libcups2 libXcomposite1 libXdamage1 libXrandr2 libgbm1 libpango-1_0-0 libcairo2 libasound2 libxkbcommon0"

# Android builds run on JDK 17
APT_JDK="openjdk-17-jdk-headless"
PACMAN_JDK="jdk17-openjdk"
DNF_JDK="temurin-17-jdk"
ZYPPER_JDK="java-17-openjdk-devel"

OS_RELEASE_FILE="${OS_RELEASE_FILE:-/etc/os-release}"
ID=
ID_LIKE=
PRETTY_NAME=
VERSION_CODENAME=
DEBIAN_CODENAME=

if [ -r "$OS_RELEASE_FILE" ]; then
	. "$OS_RELEASE_FILE"
fi

# The RHEL family names Fedora in ID_LIKE, but does not have these packages.
FAMILY=

case "$ID" in
	rhel | centos | rocky | almalinux | ol) ;;

	*)
		for name in $ID $ID_LIKE; do
			case "$name" in
				ubuntu | debian | linuxmint) FAMILY=apt ;;
				arch | cachyos | endeavouros | manjaro) FAMILY=pacman ;;
				fedora | nobara) FAMILY=dnf ;;
				suse | opensuse*) FAMILY=zypper ;;
			esac

			if [ -n "$FAMILY" ]; then
				break
			fi
		done
		;;
esac

SUDO=sudo

if [ "$(id -u)" -eq 0 ]; then
	SUDO=
fi

COMMANDS=()
ASSUME_YES=
JDK_HINT=

case "$FAMILY" in
	apt)
		if [ "${DEBIAN_CODENAME:-$VERSION_CODENAME}" = "trixie" ]; then
			APT_JDK=
			JDK_HINT="Debian 13 has no package for JDK 17, which Android builds need. Install it from https://adoptium.net/installation/linux"
		fi

		ASSUME_YES=${IS_CONFIRMED:+ -y}
		COMMANDS+=("$SUDO apt-get update")
		COMMANDS+=("$SUDO apt-get install$ASSUME_YES $APT_PACKAGES $APT_WEB_PACKAGES $APT_JDK")
		;;

	pacman)
		ASSUME_YES=${IS_CONFIRMED:+ --noconfirm}
		COMMANDS+=("$SUDO pacman -S --needed$ASSUME_YES $PACMAN_PACKAGES $PACMAN_WEB_PACKAGES $PACMAN_JDK")
		;;

	dnf)
		# Fedora has JDK 17 only in the repository of Adoptium, which this package adds disabled.
		ASSUME_YES=${IS_CONFIRMED:+ -y}
		COMMANDS+=("$SUDO dnf install$ASSUME_YES $DNF_PACKAGES $DNF_WEB_PACKAGES adoptium-temurin-java-repository")
		COMMANDS+=("$SUDO dnf config-manager setopt adoptium-temurin-java-repository.enabled=1")
		COMMANDS+=("$SUDO dnf install$ASSUME_YES $DNF_JDK")
		;;

	*)
		echo "This script does not install packages on ${PRETTY_NAME:-this system}."

		if [ "$FAMILY" = "zypper" ]; then
			echo "Install these packages with zypper:"
			echo "$ZYPPER_PACKAGES $ZYPPER_WEB_PACKAGES $ZYPPER_JDK"
		else
			echo "Install the packages for these, which have the following names on Fedora:"
			echo "$DNF_PACKAGES $DNF_WEB_PACKAGES"
			echo "Android builds also need JDK 17."
		fi

		# Nothing was installed, so a script that calls this one has to stop.
		[ -n "$IS_PRINT_ONLY" ] && exit 0
		exit 1
		;;
esac

for index in "${!COMMANDS[@]}"; do
	read -ra words <<< "${COMMANDS[$index]}"
	COMMANDS[index]="${words[*]}"
	echo "${COMMANDS[$index]}"
done

if [ -n "$JDK_HINT" ]; then
	echo "$JDK_HINT" >&2
fi

if [ -n "$IS_PRINT_ONLY" ]; then
	exit 0
fi

if [ -z "$IS_CONFIRMED" ]; then
	answer=
	read -r -p "Run these commands? [y/N] " answer || true

	case "$answer" in
		y | Y | yes) ;;
		*) echo "Nothing was installed."; exit 1 ;;
	esac
fi

for command in "${COMMANDS[@]}"; do
	read -ra words <<< "$command"
	"${words[@]}"
done

echo "To build Android apps, see \"Build Android apps\" in README.md."
