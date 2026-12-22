# gh_action_build.sh and gh_action_package.sh load this with "source". Each of their jobs starts with a new container of the Steam Runtime sniper SDK.
# Elsewhere SYSROOT names the folder of the unpacked SDK, which then has to have libevent-dev.

SYSROOT_ARGUMENTS=()

if [ -n "${SYSROOT:-}" ]; then
	SYSROOT_ARGUMENTS=(--sysroot "$SYSROOT")
else
	apt-get update
	apt-get install -y libevent-dev
fi
