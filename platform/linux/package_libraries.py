"""Which libraries the package takes from the system, and which versions their symbols may have."""

# What Ubuntu 20.04, the oldest supported system, provides.
NEWEST_VERSIONS = {
    "GLIBC": "2.31",
    "GLIBCXX": "3.4.28",
    "CXXABI": "1.3.12",
}

# Each name maps to the reason why every desktop system has the library. The package holds all others.
GLIBC = "part of glibc, which cannot be bundled"
GCC = "runtime of the system's compiler, which graphics drivers load in their own version"
GRAPHICS = "belongs to the graphics driver"
X11 = "client library of X11, which GTK 3 and Qt need"
WAYLAND = "client library of Wayland, which graphics drivers load in their own version"
SOUND = "client library of the system's sound server"
FONTS = "reads the system's font configuration, and GTK 3 and Qt need it"
TEXT_LAYOUT = "needed by GTK 3, and works with the system's FreeType"
COMPRESSION = "needed by the system's package manager and graphics drivers"
ENCRYPTION = "part of GnuPG, which the system's package manager needs"

SYSTEM_LIBRARIES = {
    "ld-linux-x86-64.so.2": GLIBC,
    "libc.so.6": GLIBC,
    "libdl.so.2": GLIBC,
    "libm.so.6": GLIBC,
    "libpthread.so.0": GLIBC,
    "librt.so.1": GLIBC,

    "libgcc_s.so.1": GCC,
    "libstdc++.so.6": GCC,

    "libGL.so.1": GRAPHICS,

    "libX11.so.6": X11,
    "libXcursor.so.1": X11,
    "libXext.so.6": X11,
    "libXfixes.so.3": X11,
    "libXi.so.6": X11,
    "libXrandr.so.2": X11,
    "libxkbcommon.so.0": X11,

    "libwayland-client.so.0": WAYLAND,
    "libwayland-cursor.so.0": WAYLAND,
    "libwayland-egl.so.1": WAYLAND,

    "libasound.so.2": SOUND,
    "libpulse.so.0": SOUND,

    "libfontconfig.so.1": FONTS,
    "libfreetype.so.6": FONTS,
    "libpng16.so.16": FONTS,

    "libfribidi.so.0": TEXT_LAYOUT,
    "libharfbuzz.so.0": TEXT_LAYOUT,

    "libz.so.1": COMPRESSION,

    "libgcrypt.so.20": ENCRYPTION,
}

# Chromium, which shows the web views, takes these from the system in every browser that is based on it.
GTK = "part of GTK 3 and what it needs"
BROWSER = "needed by the browsers of the distributions"
DESKTOP = "needed by every desktop session"

WEB_VIEW_LIBRARIES = {
    "libatk-1.0.so.0": GTK,
    "libatk-bridge-2.0.so.0": GTK,
    "libatspi.so.0": GTK,
    "libcairo.so.2": GTK,
    "libcups.so.2": GTK,
    "libexpat.so.1": GTK,
    "libgio-2.0.so.0": GTK,
    "libglib-2.0.so.0": GTK,
    "libgobject-2.0.so.0": GTK,
    "libpango-1.0.so.0": GTK,

    "libnspr4.so": BROWSER,
    "libnss3.so": BROWSER,
    "libnssutil3.so": BROWSER,
    "libsmime3.so": BROWSER,

    "libdbus-1.so.3": DESKTOP,
    "libudev.so.1": DESKTOP,

    "libgbm.so.1": GRAPHICS,

    "libXcomposite.so.1": X11,
    "libXdamage.so.1": X11,
    "libxcb.so.1": X11,
}

# The SDK's own libSDL2 only passes calls on to SDL 3, which needs newer system libraries than Ubuntu 20.04 has.
PREFERRED_FOLDERS = {
    "libSDL2-2.0.so.0": "sdl2-classic",
}
